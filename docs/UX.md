# Haft UX profile

How apps built on Haft look and behave. The aim is that someone who knows one of them already knows the next: only what the app
*does* is new. [Dirk](https://github.com/Fubar83/dirk) is the reference; where this text leaves something open, do what Dirk does.

**Must** is what makes the apps one family. **Should** can be broken for a reason that you could explain to a user.

## Principles

1. **The content is the app.** Bars are thin, and colour means something. Nothing is there for decoration.
2. **Everything by keyboard, everything by mouse.** Every action must be in the command list (F1). Frequent ones get a key as well.
3. **Never wait for the disk or the network in a frame.** Work happens on another thread, and the window keeps answering.
4. **Undo rather than ask.** A question is only for what can't be taken back.
5. **Nothing moves by itself.** What the user looks at or points at stays where it is when results arrive.
6. **Remember.** The app opens the way it was left. Settings happen where they matter, not in a settings window.
7. **Quiet.** No splash screens, tours, badges, sounds, or messages about the app itself.
8. **There at once.** The first picture already has the content in it, not an empty window that fills up.

In code, for the last one: call `Warm` before `Run`, as soon as it is certain that there will be a window, and start reading the content in
`AppDesc::on_start`. Loading the graphics driver takes longer than anything else, so what is ready by then costs no time.

## The window

```
+------------+------------------------------------+
| tools      | tabs, or the title         _  []  X|  ux::Title   32
| side panel | navigation: where, and what for    |  ux::Bar     30
|            +------------------------------------+
| sections   |                                    |
| of places  | content                            |
|            +------------------------------------+
|            | state: counts, selection           |  ux::Status  25
+------------+------------------------------------+
```

| Part | Must | Leave it out when |
|---|---|---|
| Title strip | Holds the tabs or the title, and the window buttons on the right. Empty space in it drags the window | Never |
| Side panel | Left, `theme.side`, opened and closed with Ctrl+B, resizable from 150 to 340 | There are fewer than about five places to go to |
| Navigation bar | Back, forward and up on the left, then the place, then tools for the content on the right | The app has a single view |
| Status bar | Says what is there and what is selected, in `ux::Small`. Not for messages | There is nothing to count |
| Inspector | Right, about the selected item, opened and closed with Alt+P | The details fit in the row |

There must be no menu bar, ribbon, or toolbar with large buttons. The command list replaces them.
Panels fold away before the content gets too narrow: the side panel first. Apps must work at 520 x 340, the smallest window.

## Look

**Colours** come from `ui.theme`, always. A colour of its own is only for data, such as file types in a map, and must work in all
four themes. Mix it with `theme.panel` or `theme.text` instead of picking one per theme.

| Colour | For | Not for |
|---|---|---|
| `window` | The title strip and bars around the content | Content |
| `side`, `panel`, `raised` | Side panels, content, popups. In that order they come closer to the user | Making one row or box stand out |
| `text`, `muted`, `faint` | What it is, more about it, hints and what is off | `faint` for anything that has to be read |
| `accent` | The active tab, focus, the main button, progress. A few spots per window | Headings, large areas, decoration |
| `selection` | Selected rows and the current choice in a list | Hover, which is `hover` |
| `danger` | What destroys something, and errors | Warnings that need no action |

A state must not be shown by colour alone: add an icon, a letter or a word.

**Text** has five styles. There is no larger one, and emphasis is Semibold, never capitals or italics.

| Style | Size | For |
|---|---|---|
| `ux::Body` | 12.5 | Everything, unless a line below fits |
| `ux::Strong` | 12.5 Semibold | A title in a bar, the name of the selected thing |
| `ux::Heading` | 14 Semibold | Headings within a page |
| `ux::Note` | 12 | An explanation under something |
| `ux::Small` | 11.5 | Status bar, details at the end of a row |

`Font::Mono` is for code, hashes, and numbers that change in place. Numbers in columns are aligned right.

**Sizes** are in `namespace ux`. Use them instead of numbers, so that a change reaches every app.

| | |
|---|---|
| Rows | `RowSmall` 22, `Row` 26, `RowLarge` 32. The user picks with Ctrl+Up and Ctrl+Down where there is a long list |
| Controls | `Control` 30 for fields, sliders and segments; `Button` 28 |
| Space | `Gap` 8 between things that belong together, `GapGroup` 20 between groups, `Pad` 12 from the edge of a panel |
| Corners | 3 inside something, 4 for controls, 5 for popups. None for panels and bars |

Panels are divided by a line of 1 in `theme.border`, not by space or shadows. Only what floats has a shadow.

**Icons** are from `haft::icon`, 13 in rows and bars, 12 in the navigation bar. The same icon must mean the same in all apps. An icon
without a word needs a tooltip, with its key in brackets: `Up (Backspace)`.

**Motion** says where something went, in about 0.1 seconds, by `ui.Animate`. Never make the user wait for it, never loop it, and
don't animate content that arrives. `ui.animations` turns all of it off.

## Components

### Actions

| Component | Use it for | Do NOT use it for |
|---|---|---|
| `Palette` as the command list, F1 | Every command of the app, with its key. Must be there | Data with more than a name and a detail: that is a list in the content |
| `Palette` for going somewhere, Ctrl+P | Finding one thing among many by typing | Fewer than about seven choices: `Menu` |
| `Menu` | Actions on the thing under the mouse, also with F10. Choosing one of several in a bar | The only way to an action. Menus within menus. More than about 15 entries |
| `Button`, Primary | The one thing that this view is for | More than one per view or dialog. Anything destructive outside a dialog |
| `Button`, Normal | Other actions in forms and tools | Going somewhere. Rows of tools: `IconButton` |
| `Button`, Ghost | Small extra actions next to content | The main action: it doesn't look like a button until the mouse is there |
| `IconButton` | Tools in bars that are used often and have a well known icon | Rare or unusual actions. Those have a name in the command list |

An action that can't be used now is grey in a bar, so that nothing jumps, and left out of the command list.

### Choices and input

| Component | Use it for | Do NOT use it for |
|---|---|---|
| `Toggle` | Something on or off that works at once | A choice that waits for OK: `Checkbox` |
| `Checkbox` | Choices in a form or dialog, or several from a list | Turning something on right away: `Toggle`. One of several: `Segmented` |
| `Segmented` | One of two to five short choices, all worth seeing | More, or long names: a `Button` that opens a `Menu`. Moving between places: tabs |
| `Slider` | A value where the feel matters more than the number, seen at once | Exact numbers: `TextField` |
| `KeyField` | A key that the user chooses, up to three side by side. Show `why` below, and which command loses the key | Text. Keys that must stay as they are, such as the arrows in a list |
| `TextField` | A line of text. As a filter or search with `icon::Search`, or `flat` in a bar | Several lines, which Haft can't do yet. Choosing among known values: `Palette` |

There is no drop-down list, date picker or spin box. Use a button with a menu, and text that is understood generously.
A placeholder is an example or a hint, never the label. Check input while it is typed, say what is wrong next to it, and don't
stop the typing.

### Content

| Component | Use it for | Do NOT use it for |
|---|---|---|
| `BeginScroll`, `EndScroll` | Anything longer than its place. Only make the rows that are in view | A scroll region inside another one that scrolls the same way |
| `TableHeader` | Items with properties worth comparing and sorting by | One or two properties: plain rows, with the detail in `muted` on the right |
| `Section` | Groups in a side panel that not everyone needs | Hiding settings or errors. Sections in sections |
| `TabBar` | Several places or documents that are open at once and are the user's own | Fixed parts of the app: side panel or `Segmented`. Steps of a task |
| `Splitter` | Between panels whose best size depends on the content | Making up for a layout that doesn't fit |
| `Empty` | A place with nothing in it: say why, and what to do | While loading: leave it blank, and only say so after a moment, about 0.15 seconds |

Lists must behave alike: the arrow keys move a cursor, Space marks, Shift extends, Ctrl+A marks all, Enter opens, typing filters, and Escape
clears first the filter and then the marks. A click selects, a double click opens, a right click opens the menu for what is marked.

### Messages

| Component | Use it for | Do NOT use it for |
|---|---|---|
| Nothing | An action whose result can be seen. This is the usual case | |
| `Toast` | A result that can't be seen, or why nothing happened. One line, gone in three seconds | What has to be read or answered. Errors that cost the user something |
| `Dialog` | A question whose answer is needed now: something final, or a name for something new | Information. Success. Anything that undo can take care of |
| `Dialog` with `danger` | What can't be undone. The button says what it does: "Delete 12 files" | Moving to the Recycle Bin, or anything else that can be brought back |
| `Form` | A few fields that belong together and are filled in at once, with the names of the fields in a column on the left | One line of text: `Dialog` with a field. More than fits at 520 x 340. Settings that could work at once: a command or `Toggle` each |
| `SignIn` | A server that asks who the user is, right after the user went there. Say which server, and what was wrong the last time | A password alone, such as for a file: `Dialog` with a `secret` field. Trying a refused password again: that locks accounts |
| `Progress` | Work of more than half a second whose length is known, with a way to stop it | Work of unknown length: say what is counted so far |
| `Tooltip` | The name and key of an icon, or text that was cut off | Anything the user needs to know to go on |

A dialog stays until it is answered. A click beside it or a visit to another program doesn't close it: that is no answer, and the
other program may be where the answer is. While a name is typed, say at once what is wrong with it (`problem`), and keep what was typed.

Never open a dialog by itself while the user is working, unless their own action needs the answer. Then:

- Finish everything that doesn't need it first, and ask once about all of the rest, not once for each.
- Open it with `by_itself`, so that for a moment no key answers it. The user may be typing.
- Say what is in the way and how to get past it, in words: "“Report.docx” is open in Word". Never an error code.
- Offer to try again where trying again can help, and to skip where the rest can go on without it.

Never show message boxes, progress windows or error windows of Windows itself. Exceptions are what only Windows may ask, such as
permission as an administrator, and its Properties window.

## Keys

These must mean the same everywhere. If an app has no such thing, the key does nothing: don't give it another meaning.

| Keys | |
|---|---|
| F1, Ctrl+Shift+P | All commands |
| Ctrl+P | Go to |
| Ctrl+F, F3 | Filter or find here |
| Ctrl+Shift+F | Search everywhere |
| Ctrl+T, Ctrl+W, Ctrl+Shift+T | New tab, close it, reopen it |
| Ctrl+Tab, Ctrl+Shift+Tab | Next and previous tab |
| Alt+N, Alt+Shift+N | New window, move this tab to a new window |
| Ctrl+N | New item |
| Alt+Left, Alt+Right, Backspace | Back, forward, up |
| F2, F5, Del | Rename, refresh, delete |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+A | As in Windows |
| F10, Alt+Enter | Menu of the item, properties |
| Ctrl+B, Alt+P | Side panel, inspector |
| Ctrl +, Ctrl -, Ctrl+0 | Size of the interface |
| Tab, F6 | Next pane, if there are two. In a form or dialog, Tab goes to the next field or button |
| Esc | One step back: popup, drag, filter, marks. Never closes the window |

An app's own keys: Ctrl+Shift and a letter, or Alt and a letter. Always show them in the command list, menus and tooltips.

An app may let the user choose other keys. Then:

- The table above is what they are at first. Each key does one thing: giving it to a command takes it from the one that had it, and the
  form says which that is before it is saved.
- Every place that names a key shows the one that works now. A command without a key is called by its name.
- `KeyProblem` says which keys can't be chosen, such as letters alone, and why. While text is typed, the keys that a text field needs are its own.
- One command puts all the usual keys back.

## Tabs and windows

- Tabs are dragged to another place, to another pane, to another window of the same app, or outside to get a window of their own.
- Esc while dragging puts the tab back. A tab must never be lost: the old window keeps it until the new one has it.
- A tab takes along what the user would miss: the place, the filter, the cursor, and the way back.
- More tabs than fit scroll, with the wheel or the arrows. The active one is always in view.
- The window opens where it was, in the size it had, with the same columns and panels (`ui.GetPlace`, `AppDesc::place`).
- The taskbar and Alt+Tab name what is open first, then the app (`ui.WindowTitle`).
- Closing the last tab closes the window. Closing one with unsaved work is the one time to ask.
- Windows of an app share settings, also while several are open: a change in one is saved at once and shows in the others.

In code: `AppDesc::id` and `on_tab`, `ui.TabPlace`, `GiveTab`, `TabOver`, and `NewWindow` with `StartTab`. For settings, `TellWindows` after saving and
`on_told` to read them again.

## Words

- Short and plain, as said to a friend. "Copied 3 files", not "Operation completed successfully".
- Capitals only at the start: "New folder", not "New Folder". No full stop after a label, button or toast. Explanations are sentences, and have one.
- Buttons and commands start with what they do: "Copy", "Open in a new tab". Never "OK" when a verb fits, never "Yes" and "No".
- An error says what happened and what to do now. No codes, unless there is nothing better, and never blame.
- "…" after a command that asks for something before it does anything.
- Counts are right in the singular: "1 file", "2 files".

## What an app decides itself

| Free | Fixed |
|---|---|
| What the content is, and how it is drawn within `panel` | The frame around it, and how lists behave |
| Its commands, and keys for them | The keys above |
| Its icon, and an accent colour by `ui.SetAccent` | The four themes, the fonts, the sizes |
| Which parts of the window it has | Where they are |
| Its own component, if none here fits | That it uses theme colours, has a hover and a focus state, and works by keyboard |

A component that two apps need belongs in Haft. Settings go to `%LOCALAPPDATA%\<app>\settings.txt`. An app is one file that needs nothing
installed, and doesn't call home.

## When not to use Haft

- The users need a screen reader, or text in Arabic, Hebrew or Indic scripts: Haft does not support these yet.
- The app is mostly long text to write, or web pages.
- It has to run on anything but Windows.

## Before a release

- [ ] No message box, progress window or error window of Windows shows up, also when a file is in use, missing or not yours
- [ ] Every action is in the F1 list, and the whole app can be used without a mouse
- [ ] Light, Dark, Midnight and Ember have all been looked at, also with the window inactive
- [ ] It works at 520 x 340, and at 100%, 150% and 200%
- [ ] Empty, loading, a very long name, 100,000 items, no access: each looks intended
- [ ] No frame waits for the disk or the network, and nothing is drawn while nothing changes
- [ ] Everything destructive can be undone, or asks with a button that says what it does
- [ ] Every number, colour and text style comes from `ux` or `theme`
- [ ] The keys above work, or do nothing
