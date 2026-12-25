# Research: Viewer UI with a Floating Panel

## R1 Nothing behind the panel

| Way | Result |
|-----|--------|
| Move the target of the camera sideways when framing | the camera then orbits around a point beside the object, which swings behind the panel |
| Render only the free area | the picture no longer fills the window |
| **Shift the picture, like a shift lens** | chosen |

The projection gets an offset, so that the target of the camera is in the middle of the free area. The picture in the free area is exactly the
one that a window of that size would show. Only the matrix changes, so all backends behave the same. `framed()` and the camera of the start use
the proportions of the free area. Opening or collapsing the panel moves the picture sideways and nothing else; while paused, one
new picture is traced.

When less than a quarter of the window is free, the panel is ignored: an object squeezed into a narrow strip helps nobody.

**Snapshots** stay without the shift and have the size of the whole picture. They contain everything that the free area shows, and the object is
in the middle.

## R2 `Undo` under a message

The history has a number for every step. A message remembers the number of its newest step (its *mark*) when it is finished. `Undo` is
offered while the mark is still the newest step. The operation carries the mark and is refused when something else has become the newest
in the meantime, so a click cannot take back anything else.

`/undo` takes back one uninterrupted run of steps of one group. When the user moved the camera between two changes of a message, one undo
would take back only a part of it. The message then gets no mark, and its line has no `Undo`; `/undo` works step by step as before.

## R3 Commands of Claude

Constitution X demands that the chat shows the changes as text commands. In a narrow panel they hide the conversation. They are shown while
Claude works; afterwards they are folded under the line with the number of changes. Failed calls are in the answer or stay visible after
**Stop**. The commands of the local model stay visible, because it is wrong more often.

## R4 Font and icons

- **Font**: Roboto Medium stays (Apache License 2.0, in the Dear ImGui submodule). It has the Ukrainian alphabet, and its capitals are centred in the line
  to within 0.2 px, which matters for text that has to look centred. Another font would be a new dependency for a small difference.
- **Icons** are drawn with lines and circles by the project. No icon font, no licence, sharp at every scaling.

## R5 Scaling

The content scale of the window (Windows, X11) multiplies fonts and all distances. On Wayland the library scales the whole surface itself and
the factor is 1. `RTX_VIEWER_UI_SCALE` replaces the factor, for checks and for users who want larger text. The size of the window at the
start stays 1600 x 900 pixels, so that measurements stay comparable.

## R6 Background

The renderers keep their background (0.1, 0.1, 0.1), about `#1a1a1a`. The mockup has `#0e0f12`. Changing it would change the reference
image of every backend, old frame dumps and the text of the contracts, for a difference that is hardly visible. `#0e0f12` is used where there is no picture.

## R7 Two parts

`src/ui/` has what the panel knows: places and sizes, messages over the picture, what the chat folds. No UI library, unit tested.
`src/ui/imgui/` has everything that draws. The panels there use widgets with plain parameters (`widgets.hpp`); only the
implementation of the widgets knows colours and radii.
