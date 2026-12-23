#include "app/application.hpp"

#include "app/backends.hpp"
#include "assistant/replies.hpp"
#include "assistant/reply.hpp"
#include "core/log.hpp"
#include "core/png.hpp"
#include "core/process.hpp"
#include "render/backend_registry.hpp"
#include "render/device_info.hpp"
#include "render/device_selection.hpp"
#include "scene/names.hpp"
#include "viewport/vulkan/vulkan_viewport.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rtx::app {

namespace {

void glfwErrorCallback(int code, const char* description) {
    core::logError("[glfw] {}: {}", code, description != nullptr ? description : "");
}

constexpr float kDefaultAspect = 16.0F / 9.0F;

}  // namespace

Application::Application() : framePath_(render::FramePathOptions{}) {}

Application::~Application() {
    // Reverse creation order: renderer and viewport before the instance, GLFW last.
    // The assistant follows the window: speech recognition on the CPU can be stopped only between
    // its steps, which take seconds.
    load_.reset();
    claudeChat_.reset();  // ends its process
    externalAccess_.reset();
    if (viewport_) {
        framePath_.detach(renderer_.get(), *viewport_);
    }
    renderer_.reset();
    viewport_.reset();
    sentenceChat_.reset();  // ends the process of the language model
    languageSetup_.reset();
    assistant_.reset();  // ends recording, recognition and a running download
    instance_.reset();
    if (dialogsInitialized_) {
        shutdownDialogs();
    }
    if (glfwInitialized_) {
        glfwTerminate();
    }
}

float Application::aspectRatio() const noexcept {
    if (viewportSize_.x == 0 || viewportSize_.y == 0) {
        return kDefaultAspect;
    }
    return static_cast<float>(viewportSize_.x) / static_cast<float>(viewportSize_.y);
}

std::span<const render::DeviceInfo>
Application::devicesFor(render::BackendId backend) const noexcept {
    for (const render::BackendDeviceList& list : deviceLists_) {
        if (list.id == backend) {
            return list.devices;
        }
    }
    return {};
}

void Application::refreshRendererDevices(render::BackendId backend) {
    rendererDevices_ = render::evaluateDevices(devicesFor(backend),
                                               render::backendDescriptor(backend).requirements);
}

const render::DeviceInfo* Application::currentRendererDevice() const noexcept {
    for (const render::DeviceCandidate& c : rendererDevices_) {
        if (c.info.id == deviceId_) {
            return &c.info;
        }
    }
    return nullptr;
}

void Application::requestSwitch(SwitchRequest request) {
    if (state_ != State::Idle || !activeBackend_) {
        return;
    }
    if (request.backend == *activeBackend_ && request.deviceId == deviceId_) {
        return;  // already active
    }
    pendingSwitch_ = request;
    state_ = State::Switching;
}

std::expected<void, core::Error> Application::buildRenderer(render::BackendId backend,
                                                            std::uint32_t deviceId) {
    auto renderer = createRenderer(backend, *instance_, deviceId);
    if (!renderer) {
        return std::unexpected(renderer.error());
    }
    for (const scene::SceneMesh& mesh : scene_.meshes()) {
        if (auto r = (*renderer)->addMesh(mesh.id, mesh.geometry); !r) {
            return std::unexpected(r.error());
        }
    }
    if (!scene_.instances().empty()) {
        if (auto r = (*renderer)->addInstances(renderInstances(scene_.instances())); !r) {
            return std::unexpected(r.error());
        }
    }
    renderer_ = std::move(*renderer);
    if (backend != activeBackend_) {
        refreshRendererDevices(backend);
    }
    activeBackend_ = backend;
    deviceId_ = deviceId;
    return {};
}

void Application::addStartupMessage(std::string text) {
    core::logWarn("{}", text);
    messages_.add(std::move(text));
}

std::optional<std::uint32_t>
Application::resolveDeviceOption(std::span<const render::DeviceCandidate> candidates,
                                 const std::string& text, std::string_view useVerb) {
    std::vector<render::DeviceInfo> infos;
    infos.reserve(candidates.size());
    for (const render::DeviceCandidate& c : candidates) {
        infos.push_back(c.info);
    }
    const auto match = render::matchDevice(infos, text);
    if (!match) {
        if (match.error() == render::MatchError::Ambiguous) {
            std::string names;
            for (const render::DeviceInfo& d : infos) {
                if (render::matchDevice(std::span{&d, 1}, text)) {
                    names += (names.empty() ? "" : ", ") + d.name;
                }
            }
            addStartupMessage(std::format("'{}' matches several devices: {}", text, names));
        } else {
            addStartupMessage(std::format("No device matches '{}'", text));
        }
        return std::nullopt;
    }
    for (const render::DeviceCandidate& c : candidates) {
        if (c.info.id == *match) {
            if (c.selectable) {
                return c.info.id;
            }
            addStartupMessage(std::format("{} cannot {}: {}", c.info.name, useVerb, c.reason));
            return std::nullopt;
        }
    }
    return std::nullopt;
}

bool Application::initialize(const StartupOptions& options) {
    const std::optional<std::string>& requestedBackend = options.backend;
    glfwSetErrorCallback(&glfwErrorCallback);
    if (glfwInit() != GLFW_TRUE) {
        core::logError("glfwInit failed");
        return false;
    }
    glfwInitialized_ = true;
    if (glfwVulkanSupported() != GLFW_TRUE) {
        core::logError("GLFW: Vulkan is not supported on this system");
        return false;
    }

    std::uint32_t extensionCount = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&extensionCount);
    if (extensions == nullptr) {
        core::logError("GLFW could not report the required Vulkan instance extensions");
        return false;
    }
    auto instance = render::vulkan_common::VulkanInstance::create(
        std::span<const char* const>{extensions, extensionCount});
    if (!instance) {
        core::logError("Vulkan instance: {}", instance.error().message);
        return false;
    }
    instance_ = std::move(*instance);

    // Device policy: first backend in list order with a selectable discrete GPU, or the
    // preferred backend when a device supports it (constitution VI; spec FR-014, FR-016a).
    // Every backend reports its own device list (feature 004).
    const auto describePci = [](const render::DeviceInfo& d) {
        if (d.identity.pci) {
            return std::format("{:04x}:{:02x}:{:02x}.{}", d.identity.pci->domain,
                               d.identity.pci->bus, d.identity.pci->device,
                               d.identity.pci->function);
        }
        return std::string{d.identity.luid ? "no pci, luid known" : "no pci"};
    };
    deviceLists_ = enumerateBackendDeviceLists(*instance_);
    for (const auto& d : instance_->devices()) {
        core::logInfo("Device {}: {} (api {}.{}, {})", d.id, d.name,
                      render::apiVersionMajor(d.apiVersion), render::apiVersionMinor(d.apiVersion),
                      describePci(d));
    }
    for (const render::BackendDeviceList& list : deviceLists_) {
        if (list.id == render::BackendId::VulkanRtPipeline ||
            list.id == render::BackendId::VulkanRayQuery) {
            continue;
        }
        const std::string_view name = render::backendDescriptor(list.id).name;
        if (!list.unavailableReason.empty()) {
            core::logWarn("{}: {}", name, list.unavailableReason);
        }
        for (const auto& d : list.devices) {
            core::logInfo("{} device {}: {} (runtime {}.{}, {})", name, d.id, d.name,
                          render::apiVersionMajor(d.apiVersion),
                          render::apiVersionMinor(d.apiVersion), describePci(d));
        }
    }
    backends_ = render::evaluateBackends(deviceLists_);
    std::optional<render::BackendId> preferred;
    if (requestedBackend) {
        preferred = render::parseBackendId(*requestedBackend);
        if (!preferred) {
            core::logWarn("Unknown backend '{}'", *requestedBackend);
            std::string ids;
            for (const render::BackendDescriptor& b : render::knownBackends()) {
                ids += (ids.empty() ? "" : ", ") + std::string{b.cliId};
            }
            messages_.add(std::format("Unknown backend '{}' (use {})", *requestedBackend, ids));
        }
    }

    std::optional<std::uint32_t> renderDeviceId;
    if (auto choice = render::chooseStartupBackend(deviceLists_, preferred); choice) {
        deviceId_ = choice->device.id;
        if (preferred && *preferred != choice->backend) {
            const auto& wanted = backends_[static_cast<std::size_t>(*preferred)];
            messages_.add(std::format("Backend '{}' is not supported by {}: {}; using {}",
                                      wanted.backend.name, choice->device.name, wanted.reason,
                                      render::backendDescriptor(choice->backend).name));
        }
        refreshRendererDevices(choice->backend);
        std::uint32_t rendererDevice = choice->device.id;
        std::string_view why = "default";
        if (options.gpu) {
            if (const auto id =
                    resolveDeviceOption(rendererDevices_, *options.gpu, "be used for rendering");
                id) {
                rendererDevice = *id;
                why = "option";
            }
        }
        for (const render::DeviceCandidate& c : rendererDevices_) {
            if (c.info.id == rendererDevice) {
                core::logInfo("Renderer device: {} ({})", c.info.name, why);
                // The viewport prefers the same physical GPU: map the backend's device to the
                // Vulkan device by identity (HIPRT's ids are HIP ordinals).
                for (const render::DeviceInfo& v : instance_->devices()) {
                    if (render::sameDevice(v, c.info)) {
                        renderDeviceId = v.id;
                    }
                }
            }
        }
        // The renderer is built by performSwitch() on the second frame, after one frame with
        // the "Switching to…" / "Compiling HIPRT kernels…" overlay (FR-008); a startup failure
        // falls back to the next backend in list order (FR-009).
        pendingSwitch_ = SwitchRequest{.backend = choice->backend, .deviceId = rendererDevice};
        state_ = State::Switching;
    } else {
        core::logWarn("No capable GPU: {}", choice.error().message);
        noDeviceMessage_ =
            std::format("Ray traced rendering is not available: {}", choice.error().message);
        state_ = State::NoDevice;
        refreshRendererDevices(render::BackendId::VulkanRtPipeline);
        if (options.gpu) {
            addStartupMessage(std::format("Ignoring --gpu '{}': no renderer", *options.gpu));
        }
    }

    auto viewport = viewport::createVulkanViewport(*instance_, renderDeviceId);
    if (!viewport) {
        core::logError("Viewport: {}", viewport.error().message);
        return false;
    }
    viewport_ = std::move(*viewport);
    viewportDevices_ = viewport_->presentDevices();
    std::string_view viewportWhy = "default";
    if (options.viewportGpu) {
        if (const auto id = resolveDeviceOption(viewportDevices_, *options.viewportGpu,
                                                "present to the window");
            id) {
            if (auto set = viewport_->setDevice(*id); set) {
                viewportWhy = "option";
            } else {
                std::string name = "device " + std::to_string(*id);
                for (const render::DeviceCandidate& c : viewportDevices_) {
                    if (c.info.id == *id) {
                        name = c.info.name;
                    }
                }
                addStartupMessage(std::format("Failed to move the viewport to {}: {}", name,
                                              set.error().error.message));
                if (set.error().fatal) {
                    core::logError("The viewport could not be restored");
                    return false;
                }
            }
        }
    }
    core::logInfo("Viewport device: {} ({})", viewport_->presentDeviceName(), viewportWhy);

    if (auto dialogs = initDialogs(); !dialogs) {
        core::logWarn("{}", dialogs.error().message);
    } else {
        dialogsInitialized_ = true;
    }

    assistant_ = createAssistant(instance_->devices());
    setUpOperations();

    camera_.reset(kDefaultAspect);
    lastTime_ = glfwGetTime();
    return true;
}

int Application::run(std::span<const std::filesystem::path> objPaths,
                     const StartupOptions& options) {
    framePath_ = FramePathController(options.framePath);
    if (!initialize(options)) {
        return 1;
    }
    pendingPaths_.assign(objPaths.begin(), objPaths.end());
    if (const char* dump = std::getenv("RTX_VIEWER_DUMP_FRAME"); dump != nullptr && *dump != 0) {
        dumpPath_ = std::filesystem::path{dump};
        if (const char* exitAfter = std::getenv("RTX_VIEWER_EXIT_AFTER_DUMP");
            exitAfter != nullptr && std::string_view{exitAfter} == "1") {
            exitAfterDump_ = true;
        }
    }
    if (const char* switches = std::getenv("RTX_VIEWER_SWITCH_TEST"); switches != nullptr) {
        // Anything that is not a number means no switches.
        // NOLINTNEXTLINE(bugprone-unchecked-string-to-number-conversion)
        switchTestRemaining_ = std::max(0, std::atoi(switches));
    }
    if (const char* switches = std::getenv("RTX_VIEWER_VIEWPORT_SWITCH_TEST");
        switches != nullptr) {
        // Anything that is not a number means no switches.
        // NOLINTNEXTLINE(bugprone-unchecked-string-to-number-conversion)
        viewportSwitchTestRemaining_ = std::max(0, std::atoi(switches));
    }
    if (const char* logStats = std::getenv("RTX_VIEWER_LOG_STATS");
        logStats != nullptr && std::string_view{logStats} == "1") {
        logStats_ = true;
    }

    while (viewport_->isOpen()) {
        // The "Rebuilding viewport ..." overlay was presented on the previous frame; the rebuild
        // must happen outside a frame (Viewport::setDevice contract).
        if (state_ == State::RebuildingViewport) {
            performViewportRebuild();
        }
        waitWhilePaused();
        if (!viewport_->beginFrame()) {
            assistant_->update(false);  // a minimised window ends the recording
            pollLoad();
            updateAssistants();
            updateOperations();
            continue;
        }
        const double now = glfwGetTime();
        const float dt = static_cast<float>(std::clamp(now - lastTime_, 0.0, 0.25));
        phases_.longest = std::max(phases_.longest, (now - lastTime_) * 1000.0);
        lastTime_ = now;

        frameStart_ = now;
        frame(dt);

        if (auto r = viewport_->endFrame(); !r) {
            core::logError("Present failed: {}", r.error().message);
            return 1;
        }
        phases_.other += (glfwGetTime() - frameStart_) * 1000.0;
        ++phases_.frames;
    }
    return exitCode_;
}

void Application::waitWhilePaused() {
    auto activity = render::UiActivity::Idle;
    if (state_ == State::Switching || state_ == State::RebuildingViewport) {
        activity = render::UiActivity::Busy;
    } else if (state_ == State::Loading || assistant_->busy() || assistant_->download().busy() ||
               languageSetup_->busy() || sentenceChat_->busy() || claudeChat_->busy()) {
        activity = render::UiActivity::Progress;
    }
    const auto timeout = pause_.nextWait(activity);
    if (timeout > std::chrono::milliseconds::zero() && viewport_->waitEvents(timeout)) {
        pause_.inputArrived();
    }
}

void Application::setPaused(bool paused) {
    pause_.setPaused(paused);
    if (paused) {
        core::logInfo("Rendering paused");
        return;
    }
    core::logInfo("Rendering resumed ({} frames traced while paused)", pause_.framesWhilePaused());
    // No value from before the pause is mixed into the new averages.
    stats_ = render::RollingStats{};
    phases_ = PhaseTimes{};
}

ui::UiState Application::uiState() const {
    ui::UiState state;
    state.backendName = renderer_ ? renderer_->name() : std::string_view{"Vulkan RT pipeline"};
    state.gpuName = renderer_ ? std::string_view{renderer_->device().name} : "none";
    state.meshCount = scene_.meshes().size();
    state.instanceCount = scene_.instances().size();
    if (state_ == State::Loading && load_ != nullptr) {
        state.loadingFileName = load_->fileName();
    }
    if (state_ == State::NoDevice) {
        state.noDeviceMessage = noDeviceMessage_;
    }
    if (state_ == State::Switching && pendingSwitch_) {
        const render::BackendDescriptor& target =
            render::backendDescriptor(pendingSwitch_->backend);
        std::string name{target.name};
        if (pendingSwitch_->backend == activeBackend_) {
            for (const render::DeviceCandidate& c : rendererDevices_) {
                if (c.info.id == pendingSwitch_->deviceId) {
                    name += " on " + c.info.name;
                }
            }
        }
        if (!target.preparationText.empty() && backendNeedsPreparation(target.id)) {
            state.preparingText = std::string{target.preparationText};
        }
        state.switchingToName = name;
    }
    state.backends = backends_;
    state.activeBackend = activeBackend_;
    state.rendererDevices = rendererDevices_;
    if (activeBackend_) {
        state.activeRendererDevice = deviceId_;
    }
    state.viewportBackendName = "Vulkan";
    state.viewportDevices = viewportDevices_;
    state.activeViewportDevice = viewport_->presentDeviceId();
    state.vsync = viewport_->vsync();
    state.paused = pause_.paused();
    if (state_ == State::RebuildingViewport && pendingViewportDevice_) {
        for (const render::DeviceCandidate& c : state.viewportDevices) {
            if (c.info.id == *pendingViewportDevice_) {
                state.rebuildingViewportName = c.info.name;
            }
        }
    }
    state.interop = framePath_.availability();
    state.interopState = framePath_.userState();
    state.frameConfig = framePath_.configuration();
    state.interopPossible = framePath_.sameGpu();
    state.interopControlsEnabled =
        state_ == State::Idle && renderer_ != nullptr && framePath_.sameGpu();
    state.openEnabled = state_ == State::Idle || state_ == State::NoDevice;
    return state;
}

void Application::frame(float dtSeconds) {
    // The "Switching to ..." overlay was presented on the previous frame; the rebuild may now
    // stall the window (spec clarification).
    if (state_ == State::Switching && pendingSwitch_) {
        performSwitch();
    }
    pollLoad();

    ui::UiState state = uiState();
    if (!pause_.paused()) {
        state.stats = stats_.snapshot();
    }
    if (logStats_ && state.stats.valid &&
        (state.stats.avgGpuMs != lastLogged_.avgGpuMs || state.stats.fps != lastLogged_.fps)) {
        lastLogged_ = state.stats;
        const double n = phases_.frames > 0 ? static_cast<double>(phases_.frames) : 1.0;
        core::logInfo("stats: {} avg {:.3f} ms fps {:.1f} | cpu per frame: render {:.2f} ms, "
                      "upload {:.2f} ms, ui+present {:.2f} ms, longest frame {:.1f} ms | path {}",
                      state.backendName, state.stats.avgGpuMs, state.stats.fps, phases_.render / n,
                      phases_.upload / n, phases_.other / n, phases_.longest,
                      render::describe(framePath_.configuration()));
        phases_ = PhaseTimes{};
    }
    const ui::UiActions actions =
        mainWindow_.draw(state, messages_, [&] { viewport_->drawFrame(); });
    drawAssistant();
    viewportSize_ = actions.viewportContentSize;

    if (actions.quitRequested) {
        viewport_->requestClose();
    }
    if (actions.requestedVsync) {
        viewport_->setVsync(*actions.requestedVsync);
    }
    if (actions.requestedPause) {
        setPaused(*actions.requestedPause);
    }
    if (actions.requestedInteropState && state_ == State::Idle) {
        framePath_.setUserState(*actions.requestedInteropState);
    }
    if (actions.openRequested && (state_ == State::Idle || state_ == State::NoDevice)) {
        beginLoad();
    }
    std::optional<render::BackendId> requestedBackend = actions.requestedBackend;
    if (!requestedBackend && switchTestRemaining_ > 0 && state_ == State::Idle && activeBackend_ &&
        scriptedSceneReady()) {
        // Next supported backend after the active one in list order, wrapping around.
        const std::size_t count = backends_.size();
        const auto active = static_cast<std::size_t>(*activeBackend_);
        for (std::size_t step = 1; step < count + 1 && !requestedBackend; ++step) {
            const render::BackendAvailability& b = backends_[(active + step) % count];
            if (b.supported && b.backend.id != *activeBackend_) {
                requestedBackend = b.backend.id;
            }
        }
        if (requestedBackend) {
            --switchTestRemaining_;
        } else {
            switchTestRemaining_ = 0;  // nothing to switch to
        }
    }
    if (requestedBackend && activeBackend_ && *requestedBackend != *activeBackend_) {
        // Keep the physical GPU when the new backend can use it, else its first selectable.
        const auto candidates =
            render::evaluateDevices(devicesFor(*requestedBackend),
                                    render::backendDescriptor(*requestedBackend).requirements);
        if (const auto device = render::defaultDeviceFor(candidates, currentRendererDevice());
            device) {
            requestSwitch(SwitchRequest{.backend = *requestedBackend, .deviceId = *device});
        }
    } else if (actions.requestedRendererDevice && activeBackend_) {
        requestSwitch(SwitchRequest{.backend = *activeBackend_,
                                    .deviceId = *actions.requestedRendererDevice});
    }
    std::optional<std::uint32_t> requestedViewportDevice = actions.requestedViewportDevice;
    if (!requestedViewportDevice && viewportSwitchTestRemaining_ > 0 &&
        (state_ == State::Idle || state_ == State::NoDevice) && scriptedSceneReady() &&
        switchTestRemaining_ == 0) {
        for (const render::DeviceCandidate& c : viewportDevices_) {
            if (c.selectable && c.info.id != viewport_->presentDeviceId()) {
                requestedViewportDevice = c.info.id;
                break;
            }
        }
        if (requestedViewportDevice) {
            --viewportSwitchTestRemaining_;
        } else {
            viewportSwitchTestRemaining_ = 0;  // nothing to switch to
        }
    }
    if (requestedViewportDevice && (state_ == State::Idle || state_ == State::NoDevice) &&
        *requestedViewportDevice != viewport_->presentDeviceId()) {
        pendingViewportDevice_ = requestedViewportDevice;
        stateBeforeRebuild_ = state_;
        state_ = State::RebuildingViewport;
    }
    if ((state_ == State::Idle || state_ == State::NoDevice) && !pendingPaths_.empty()) {
        openModel(std::move(pendingPaths_.front()), LoadPurpose::CommandLine);
        pendingPaths_.pop_front();
    }
    updateOperations();
    if (state_ == State::Idle) {
        renderScene(actions, dtSeconds);
    } else {
        unsignalledRead_ = true;
    }
}

void Application::drawAssistant() {
    assistantPanel_.draw({.assistant = assistant_.get(),
                          .responder = &responder_,
                          .setup = languageSetup_.get(),
                          .sentences = sentenceChat_.get(),
                          .claude = claudeChat_.get(),
                          .external = externalAccess_.get()});
    updateAssistants();
    if (state_ == State::Idle && pendingPaths_.empty() &&
        voiceTest_.update(*assistant_, glfwGetTime())) {
        viewport_->requestClose();
    }
}

void Application::updateAssistants() {
    languageSetup_->update();
    sentenceChat_->update();
    claudeChat_->update();
    externalAccess_->update();
}

void Application::setUpOperations() {
    operations_ = std::make_unique<operations::SceneOperations>(
        editor_, createModelCatalog(loader_), [this](const scene::MeshSource& source) {
            startLoad(std::get<scene::FileSource>(source).path, LoadPurpose::Operation);
        });
    const auto answer = [this](assistant::Reply reply) {
        if (commandTest_.active()) {
            core::logInfo("chat > {}{}", reply.error ? "[error] " : "",
                          assistant::plainText(reply));
        }
        assistant_->addReply(std::move(reply));
    };
    commandChat_ = std::make_unique<assistant::CommandChat>(*operations_, answer);
    assistant_->onCommand([this](std::string_view text) { commandChat_->run(text); });

    languageSetup_ = createLanguageSetup(instance_->devices());
    sentenceChat_ =
        std::make_unique<assistant::SentenceChat>(*operations_, createLanguageModel(), answer);
    sceneTools_ =
        std::make_unique<mcp::SceneTools>(*operations_, [this] { return takeSnapshot(); });
    claudeChat_ =
        std::make_unique<assistant::ClaudeChat>(*operations_, *sceneTools_, createClaude(), answer);
    responder_ = startResponder();
    externalAccess_ = std::make_unique<mcp::ExternalAccess>(
        *operations_, *sceneTools_, externalAccessConfig(), [answer](const operations::Step& step) {
            assistant::Reply reply = assistant::describe(step);
            reply.blocks.insert(reply.blocks.begin(), "From another Claude Code session:");
            answer(std::move(reply));
        });
    if (externalAccessWanted()) {
        externalAccess_->setEnabled(true);
        if (!externalAccess_->problem().empty()) {
            addStartupMessage(externalAccess_->problem());
        }
    }
    assistant_->onSentence([this](std::string_view text) -> std::optional<std::string> {
        if (responder_.claude) {
            auto refusal = claudeChat_->refusal(text);
            if (!refusal) {
                claudeChat_->run(text, responder_.model());
            }
            return refusal;
        }
        if (!languageSetup_->ready()) {
            return "Sentences need a language model; it can be downloaded below. Commands with / "
                   "work without it";
        }
        auto refusal = sentenceChat_->refusal(text);
        if (!refusal) {
            sentenceChat_->run(text, languageSetup_->engine());
        }
        return refusal;
    });
}

bool Application::scriptedSceneReady() const {
    return pendingPaths_.empty() && load_ == nullptr && commandTest_.finished();
}

void Application::updateOperations() {
    if ((state_ != State::Idle && state_ != State::NoDevice) || !pendingPaths_.empty()) {
        return;
    }
    commandTest_.update(*assistant_,
                        operations_->idle() && !sentenceChat_->busy() && !claudeChat_->busy(),
                        [this] { claudeChat_->stop(); });
    operations_->update();
    sceneTools_->update();
}

std::expected<mcp::ToolResult, core::Error> Application::takeSnapshot() {
    if (renderer_ == nullptr) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               "There is no picture: no GPU can render the scene");
    }
    constexpr float kLongestSide = 768.0F;
    const float aspect = aspectRatio();
    const auto side = [](float length) {
        return static_cast<std::uint32_t>(std::max(1L, std::lround(length)));
    };
    const render::Extent2D extent{.width = side(kLongestSide * std::min(1.0F, aspect)),
                                  .height = side(kLongestSide / std::max(1.0F, aspect))};
    // Through the CPU path whatever the window uses. Not part of the statistics.
    auto result = renderer_->render(render::makeCameraData(camera_, aspect), extent);
    if (!result) {
        return std::unexpected(std::move(result.error()));
    }
    std::vector<std::uint8_t> rgb;
    rgb.reserve(extent.pixelCount() * 3);
    for (const glm::vec4& pixel : result->frame.pixels) {
        for (int c = 0; c < 3; ++c) {
            rgb.push_back(
                static_cast<std::uint8_t>(std::lround(std::clamp(pixel[c], 0.0F, 1.0F) * 255.0F)));
        }
    }
    const auto text = [](const glm::vec3& v) {
        return std::format("[{:.2f}, {:.2f}, {:.2f}]", v.x, v.y, v.z);
    };
    return mcp::ToolResult{
        .text =
            std::format("The scene as the user sees it now, {}x{} pixels. Camera at {}, looking "
                        "at {}. Directions in the scene: right in the picture is {}, away from "
                        "the camera is {}. Colours show the direction of the surface.",
                        extent.width, extent.height, text(camera_.eye()), text(camera_.target),
                        text(camera_.right()), text(camera_.forward())),
        .png = core::encodePng(extent.width, extent.height, rgb)};
}

void Application::openModel(std::filesystem::path path, LoadPurpose purpose) {
    const scene::SceneMesh* loaded = editor_.findMesh(scene::fileSource(path));
    if (loaded == nullptr) {
        startLoad(std::move(path), purpose);
        return;
    }
    // The file is loaded already: one more instance (specs/010-scene-commands, FR-038).
    if (auto added = editor_.addInstance(loaded->id, std::nullopt, undoableFor(purpose)); !added) {
        messages_.add(std::format("Failed to add {}: {}", loaded->name, added.error().message));
        return;
    }
    camera_.reset(aspectRatio());
}

void Application::startLoad(std::filesystem::path path, LoadPurpose purpose) {
    loadPurpose_ = purpose;
    load_ = std::make_unique<ModelLoad>(std::move(path), loader_);
    state_ = State::Loading;
    core::logInfo("Loading {}", load_->path().string());
}

void Application::performSwitch() {
    if (!pendingSwitch_) {
        state_ = State::Idle;
        return;
    }
    const SwitchRequest target = *pendingSwitch_;
    const std::optional<SwitchRequest> previous =
        activeBackend_
            ? std::optional{SwitchRequest{.backend = *activeBackend_, .deviceId = deviceId_}}
            : std::nullopt;
    pendingSwitch_.reset();
    const auto describe = [&](const SwitchRequest& r) {
        std::string text{render::backendDescriptor(r.backend).name};
        for (const render::DeviceInfo& d : devicesFor(r.backend)) {
            if (d.id == r.deviceId) {
                text += " on " + d.name;
            }
        }
        return text;
    };
    const std::string targetName = describe(target);

    // Fresh statistics: no sample of the previous backend is mixed into the new average.
    stats_ = render::RollingStats{};
    framePath_.detach(renderer_.get(), *viewport_);
    renderer_.reset();

    const double start = glfwGetTime();
    if (auto built = buildRenderer(target.backend, target.deviceId); built) {
        state_ = State::Idle;
        refreshFramePath();
        if (previous) {
            core::logInfo("Backend switched to {} ({} meshes, {} instances) in {:.3f} s, RSS {} MB",
                          targetName, scene_.meshes().size(), scene_.instances().size(),
                          glfwGetTime() - start, core::residentMemoryMb());
        } else {
            core::logInfo("Renderer started: {} in {:.3f} s", targetName, glfwGetTime() - start);
        }
        return;
    } else {  // NOLINT(readability-else-after-return): `built` is scoped to the if
        messages_.add(std::format("Failed to switch to {}: {}", targetName, built.error().message));
        core::logError("Failed to switch to {}: {}", targetName, built.error().message);
    }

    // Restore the previous backend and device; the scene and camera are untouched either way.
    if (previous) {
        const std::string previousName = describe(*previous);
        auto restored = buildRenderer(previous->backend, previous->deviceId);
        if (restored) {
            state_ = State::Idle;
            refreshFramePath();
            return;
        }
        messages_.add(
            std::format("Failed to restore {}: {}", previousName, restored.error().message));
        core::logError("Failed to restore {}: {}", previousName, restored.error().message);
    } else {
        // Startup: the next backend in list order with a selectable device (FR-009).
        for (const render::BackendAvailability& b : backends_) {
            if (!b.supported || b.backend.id == target.backend) {
                continue;
            }
            const auto candidates =
                render::evaluateDevices(devicesFor(b.backend.id), b.backend.requirements);
            const auto device = render::defaultDeviceFor(candidates, nullptr);
            if (!device) {
                continue;
            }
            const SwitchRequest fallback{.backend = b.backend.id, .deviceId = *device};
            if (auto built = buildRenderer(fallback.backend, fallback.deviceId); built) {
                messages_.add(std::format("Using {} instead", describe(fallback)));
                core::logWarn("Using {} instead", describe(fallback));
                state_ = State::Idle;
                refreshFramePath();
                return;
            }
        }
    }
    activeBackend_.reset();
    noDeviceMessage_ = "Ray traced rendering is not available: backend switch failed";
    state_ = State::NoDevice;
}

void Application::performViewportRebuild() {
    state_ = stateBeforeRebuild_;
    if (!pendingViewportDevice_) {
        return;
    }
    const std::uint32_t target = *pendingViewportDevice_;
    pendingViewportDevice_.reset();
    std::string targetName = "device " + std::to_string(target);
    for (const render::DeviceCandidate& c : viewportDevices_) {
        if (c.info.id == target) {
            targetName = c.info.name;
        }
    }

    const double start = glfwGetTime();
    framePath_.detach(renderer_.get(), *viewport_);
    auto result = viewport_->setDevice(target);
    refreshFramePath();
    if (result) {
        core::logInfo("Viewport moved to {} in {:.3f} s, RSS {} MB", targetName,
                      glfwGetTime() - start, core::residentMemoryMb());
        return;
    }
    const std::string text = std::format("Failed to move the viewport to {}: {}", targetName,
                                         result.error().error.message);
    core::logError("{}", text);
    if (result.error().fatal) {
        core::logError("The viewport could not be restored; closing");
        viewport_->requestClose();
        return;
    }
    messages_.add(text);
}

void Application::refreshFramePath() {
    if (!renderer_ || !viewport_) {
        return;
    }
    const render::DeviceInfo* viewportDevice = nullptr;
    for (const render::DeviceCandidate& c : viewportDevices_) {
        if (c.info.id == viewport_->presentDeviceId()) {
            viewportDevice = &c.info;
        }
    }
    const bool sameGpu =
        viewportDevice != nullptr && render::sameDevice(renderer_->device(), *viewportDevice);
    const std::string key = std::format("{}|{}|{}", renderer_->name(), renderer_->device().name,
                                        viewportDevice != nullptr ? viewportDevice->name : "");
    pause_.invalidate();  // the viewport loses its frame
    framePath_.refresh(renderer_.get(), *viewport_, render::makeCameraData(camera_, aspectRatio()),
                       sameGpu, key);
    // Required levels (--frame-path gpu, --frame-sync semaphore, --frames-in-flight 2) are
    // checked once, at startup; later device or backend changes fall back like `auto`.
    if (!framePathRequirementsChecked_) {
        framePathRequirementsChecked_ = true;
        if (const auto missing = framePath_.requiredLevelMissing(); missing) {
            core::logError("{}", *missing);
            messages_.add(*missing);
            exitCode_ = 1;
            viewport_->requestClose();
        }
    }
}

void Application::presentPendingFrame() {
    const auto pending = framePath_.takePending();
    if (!pending) {
        return;
    }
    if (auto presented =
            viewport_->presentSharedFrame(pending->slot, pending->frameNumber, pending->gpuSync);
        !presented) {
        framePath_.onRuntimeFailure(*renderer_, *viewport_, presented.error().message);
        pause_.invalidate();
        return;
    }
    unsignalledRead_ = false;
}

bool Application::renderOnGpuPath(const render::CameraData& camera, render::Extent2D extent) {
    FramePathController::Plan plan = framePath_.plan(*renderer_, *viewport_, extent);
    if (!plan.onGpu) {
        return false;
    }
    const double renderStart = glfwGetTime();
    if (!plan.sync.gpuSync || unsignalledRead_) {
        viewport_->waitForFrameReads();  // the previous read of the slot must be over
    }
    auto result = renderer_->render(camera, extent, &plan.sync);
    if (!result) {
        framePath_.onRuntimeFailure(*renderer_, *viewport_, result.error().message);
        return false;  // this frame goes through the CPU path
    }
    framePath_.rendered(plan.sync);
    const double uploadStart = glfwGetTime();
    if (plan.present) {
        if (auto presented = viewport_->presentSharedFrame(
                plan.present->slot, plan.present->frameNumber, plan.present->gpuSync);
            !presented) {
            framePath_.onRuntimeFailure(*renderer_, *viewport_, presented.error().message);
            return false;
        }
    }
    unsignalledRead_ = !plan.present.has_value();  // the UI then draws the previous frame again
    const double uploadEnd = glfwGetTime();
    phases_.render += (uploadStart - renderStart) * 1000.0;
    phases_.upload += (uploadEnd - uploadStart) * 1000.0;
    phases_.other -= (uploadEnd - renderStart) * 1000.0;
    if (!plan.sync.pipelined || plan.present) {
        stats_.addGpuSample(result->gpuTimeMs);
    }
    stats_.addFrameTick();

    if (dumpPath_ && scriptedSceneReady() && switchTestRemaining_ == 0 &&
        viewportSwitchTestRemaining_ == 0 && plan.present) {
        // The presented slot is complete once renderDone reached its frame number.
        if (plan.present->gpuSync) {
            (void)viewport_->waitRenderDone(plan.present->frameNumber, std::chrono::seconds{1});
        }
        if (auto pixels = viewport_->readbackSharedFrame(plan.present->slot); pixels) {
            dumpFrame(*dumpPath_, render::FrameView{.extent = extent, .pixels = *pixels});
            core::logInfo("GPU trace time of the dumped frame: {:.3f} ms", result->gpuTimeMs);
        } else {
            core::logError("Frame dump readback failed: {}", pixels.error().message);
        }
        dumpPath_.reset();
        if (exitAfterDump_) {
            viewport_->requestClose();
        }
    }
    return true;
}

void Application::dumpFrame(const std::filesystem::path& path, const render::FrameView& frame) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        core::logError("Cannot write frame dump {}", path.string());
        return;
    }
    out << "P6\n" << frame.extent.width << ' ' << frame.extent.height << "\n255\n";
    std::vector<unsigned char> row(static_cast<std::size_t>(frame.extent.width) * 3);
    for (std::uint32_t y = 0; y < frame.extent.height; ++y) {
        for (std::uint32_t x = 0; x < frame.extent.width; ++x) {
            const glm::vec4& p =
                frame.pixels[(static_cast<std::size_t>(y) * frame.extent.width) + x];
            for (int c = 0; c < 3; ++c) {
                row[(static_cast<std::size_t>(x) * 3) + static_cast<std::size_t>(c)] =
                    static_cast<unsigned char>(std::lround(std::clamp(p[c], 0.0F, 1.0F) * 255.0F));
            }
        }
        out.write(reinterpret_cast<const char*>(row.data()),
                  static_cast<std::streamsize>(row.size()));
    }
    core::logInfo("Frame dump written to {} ({}x{})", path.string(), frame.extent.width,
                  frame.extent.height);
}

void Application::beginLoad() {
    auto chosen = openObjDialog();
    if (!chosen) {
        messages_.add(chosen.error().message);
        return;
    }
    if (!chosen->has_value()) {
        return;  // cancelled: nothing changes
    }
    openModel(std::move(**chosen), LoadPurpose::FileOpen);
}

void Application::pollLoad() {
    if (state_ != State::Loading || load_ == nullptr || !load_->ready()) {
        return;
    }
    const std::string fileName = load_->fileName();
    const std::string name = scene::nameFromFile(load_->path());
    const scene::MeshSource source = scene::fileSource(load_->path());
    auto mesh = load_->take();
    load_.reset();
    state_ = renderer_ ? State::Idle : State::NoDevice;

    if (loadPurpose_ == LoadPurpose::Operation) {
        operations_->modelLoaded(std::move(mesh));  // answers in the chat; the camera stays
        return;
    }
    const auto added = std::move(mesh).and_then([&](std::shared_ptr<const scene::Mesh> loaded) {
        return editor_.addMesh(name, std::move(loaded), source, undoableFor(loadPurpose_));
    });
    if (!added) {
        messages_.add(std::format("Failed to load {}: {}", fileName, added.error().message));
        return;
    }
    const scene::Mesh& geometry = *added->mesh.geometry;
    core::logInfo("Loaded {}: {} vertices, {} triangles (mesh {}, instance {})", fileName,
                  geometry.positions.size(), geometry.triangleCount(), added->mesh.id.value,
                  added->instance.id.value);
    camera_.reset(aspectRatio());
}

void Application::renderScene(const ui::UiActions& actions, float dtSeconds) {
    if (!renderer_) {
        return;
    }
    if (!pause_.paused()) {
        scene::CameraController::update(camera_, actions.cameraInput, dtSeconds);
    }

    const render::Extent2D extent{.width = actions.viewportContentSize.x,
                                  .height = actions.viewportContentSize.y};
    if (extent.pixelCount() == 0) {
        return;  // collapsed / hidden panel: rendering pauses
    }
    if (!pause_.takeFrame(extent)) {
        unsignalledRead_ = true;
        presentPendingFrame();
        return;
    }

    const render::CameraData cameraData = render::makeCameraData(camera_, aspectRatio());
    if (renderOnGpuPath(cameraData, extent)) {
        if (pause_.paused()) {
            presentPendingFrame();
        }
        return;
    }

    const double renderStart = glfwGetTime();
    auto result = renderer_->render(cameraData, extent);
    if (!result) {
        messages_.add(std::format("Render failed: {}", result.error().message));
        return;
    }
    const double uploadStart = glfwGetTime();
    if (auto upload = viewport_->uploadFrame(result->frame); !upload) {
        messages_.add(std::format("Frame upload failed: {}", upload.error().message));
        return;
    }
    const double uploadEnd = glfwGetTime();
    phases_.render += (uploadStart - renderStart) * 1000.0;
    phases_.upload += (uploadEnd - uploadStart) * 1000.0;
    phases_.other -= (uploadEnd - renderStart) * 1000.0;  // the frame total is added in run()
    stats_.addGpuSample(result->gpuTimeMs);
    stats_.addFrameTick();

    if (dumpPath_ && scriptedSceneReady() && switchTestRemaining_ == 0 &&
        viewportSwitchTestRemaining_ == 0) {
        dumpFrame(*dumpPath_, result->frame);
        core::logInfo("GPU trace time of the dumped frame: {:.3f} ms", result->gpuTimeMs);
        dumpPath_.reset();
        if (exitAfterDump_) {
            viewport_->requestClose();
        }
    }
}

}  // namespace rtx::app
