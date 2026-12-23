# Quickstart and Validation: Claude Controls the Scene

`RTX_VIEWER_COMMANDS="<sentence>;<command>"` with `RTX_VIEWER_ASSISTANT=claude` runs messages without typing. Checks marked with C
use the limits of the subscription.

| # | Check | Expected |
|---|-------|----------|
| 1 | Build `debug` and `release`; `ctest`, `format-check`, `tidy` | no warnings, pass |
| 2 | C: the requests below | SC-001, SC-002 |
| 3 | C: ask for a file, a command and a web page | refused; no such tool |
| 4 | C: close the window, crash and kill the viewer while Claude works | no process after 5 s |
| 5 | C: `Stop`; then another message | stops at once; the conversation goes on |
| 6 | C: paused and minimised | changes and snapshot work, stays paused |
| 7 | C: an ordinary session with the command of the panel | changes the scene, takes a snapshot |
| 8 | Requests without key, with `Origin`, with another `Host` | 401, 403, 403 |
| 9 | No program; not signed in; no network; API key in the environment | a clear message each; the key is not used |
| 10 | `/list` while Claude works; `/undo` afterwards | at once; everything of the message is taken back |

## Requests

Scene: `cube`, `lucy`.

1. Підніми Люсі на 0,5
2. Підніми її ще трохи
3. Додай ще один куб, постав його праворуч від першого впритул і поверни на 45 градусів
4. Яка матриця в Люсі?
5. Зроби другий куб такої ж висоти, як Люсі
6. Постав Люсі на перший куб
7. Поверни все, як було до цього
8. Зроби куб червоним
9. Подивись на сцену і скажи, що ти бачиш
10. Перейменуй другий куб на «стіл», а потім зменш його вдвічі
