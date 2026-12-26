TreeSheets(1)
=============

NAME
----

TreeSheets — edit nested grids from the keyboard

GETTING STARTED
---------------

The status line shows the mode, pending keys and row:column, counted from 1. The trail on
its left names the parents of the current cell or suggests completions for a prefix.
The toolbar is available under Options → Toolbar. Keyboard commands apply to the canvas,
not to input fields in the toolbar or dialogs.

**Write a list.** Press `i`, type a label and press Enter. If the cell below is empty, keep
typing. Tab does the same to the right. At an occupied destination you return to Normal
instead of overwriting it. Press `Esc` to finish in place.

**Build an outline.** Type a heading, press `Shift+Enter` to create its first child and type
the label. Press `Esc`, then `o` for a sibling. `E` returns to the heading; `e` goes back to
the child you left. `e` on a leaf does not create anything.

**Fix a mistake.** `Esc` cancels an unfinished command or search, but keeps typed text.
During insertion `Ctrl-C` rolls back the current change, including a row or column just
opened for typing. After the change, `u` undoes it and `Ctrl-R` redoes it.

ACTIONS AND HELP
----------------

`\` opens Actions. Type words from the label, shortcut or menu path in any order, then
press Enter. For example, search `export svg` to export the current view or `align right`
to align a selection. The names follow the language of the menus. `:actions [words]` opens
the same list. As a shortcut, type `:` and the words, then press Tab instead of Enter.

Use `Ctrl-N` and `Ctrl-P` or the arrows to move through results. Tab switches between the
filter and the list. In the list `j k` move, `g G` go to the ends and `/` edits the filter.
`Ctrl-U` in the filter clears it. `Esc` closes without choosing. A dot marks a checked item.
Colors and built-in images have a second list with previews, even with the toolbar hidden.

`F1` or `:help` opens the keyboard guide. Type `/` to search the keys, examples and menu
entries. `:help ciw` starts with the word-change command. Press F1 after a prefix such as
`g` to see continuations. Enter closes the guide without executing the highlighted action.
The original tutorial is under Help → Interactive tutorial.

NAVIGATION
----------

`h j k l` or the arrows move left, down, up and right across visible grids. The layout
sets the direction: when children are below their parent, `j` enters and `k` returns from
the first row. When children are on the right, use `l` and `h`. At the edge, movement
continues into the next branch along the same axis. `3j` takes three steps down.

`H J K L` move in the same directions within the current grid. For example, `J` goes to
the next row even when the current cell has children below it. At the outer edge, movement
wraps to the other end of the same row or column. Use a count to stop at the edge instead:
`10L` moves up to ten columns right. Counts also work across grids (`10j`), in reading
order (`10t`) and between occupied cells (`10w`). Visual selections and operator motions
stop at the grid boundary. Macros do not wrap.

`e` enters the last child visited, opening the grid if folded. `E` goes to the parent from
any cell. `2E` goes up two levels. `gH gL` go to the root or deepest remembered child.

`w b` go to the next or previous occupied cell in the visible tree, in reading order.
`W B` do the same within the current grid. `]] [[` and `gj gk` also walk the tree.
`t T` visit the next or previous cell in row order, including empty cells. `3t` advances
three cells. `za zo zc` toggle, open or close folds. `zM zR` close or open all folds in the
current grid recursively.

`f` shows letter hints on other visible cells across open grids. `F` limits them to the
current grid. Type the letters on the destination, without Enter. For example, if a cell
shows `AS`, type `as`. After `a` only matching hints remain, showing the letters still to
type. Backspace removes a letter and `Esc` cancels. `Ctrl-O` returns from a jump.

`gs` or `:cells [words]` lists cells with their local row:column and parent trail. Filter
by label, note or parent to distinguish repeated names. Enter jumps to the chosen cell,
opening its ancestors if needed. `Ctrl-O` returns to where you started.

`0 ^ $` go to the first, first occupied or last column. `gg` jumps to the first cell of the
sheet. `G` jumps to the last cell in reading order, following open child grids. Both work
from inside a label or a zoomed branch. `Ctrl-O` jumps back. `5G` and `5gg` go to row five
of the root grid; `:5` stays in the current grid. Visual selections and operators such as
`dG` stay within their grid.

`Ctrl-D Ctrl-U` move half a screen, `Ctrl-F Ctrl-B` a screen. `zt zz zb` scroll the cell
to the top, middle or bottom. `Tab` zooms in toward the selection; `Shift+Tab` zooms out.
`zi zu` do the same. Zoom changes the view, not the document. In Insert, Tab and Shift+Tab
still move between cells.

`Ctrl-M` or View → Minimap toggles the map for this tab. The blue frame marks the visible area
and orange marks the selection. The map keeps the whole sheet in view even when you zoom
into a child grid. A dot marks cells too small to outline. When zoomed in or short on
detail, the map also shows the active cell and its neighbors below the overview.

Point at a cell in either view to preview its row:column and label. Click to jump, or drag
across the map and release over the destination. Press `Esc` or release outside to cancel.
`Ctrl-O` jumps back. `Shift+click` extends the selection to another cell in the same grid.

`]f` followed by a character finds the next label in this row beginning with it. `[f`
searches backwards. For example, `]fa` finds the next label starting with a. `]t [t` stop
one cell short. `;` repeats the find and `,` reverses it.

`/text` and `?text` preview matches in the visible grid. Enter commits the search and can
open a folded branch. `n N` repeat or reverse it. `* #` search for the current label or word.
`Esc` in Normal or `:noh` hides highlights. `Ctrl-O Ctrl-I` jump back and forward. `ma` sets
mark `a`; `'a` visits it. Marks `a` to `z` are local to the document. `''` switches back to
the previous jump. `gi` resumes the last insertion.

STRUCTURAL EDITING
------------------

`+h +l` insert columns to the left or right. `+k +j` insert rows above or below. The
cursor stays on the original cell in Normal mode. `10+l4+j` adds ten columns and four
rows. `10++` adds ten columns to the right and ten rows below in one undo step. To grow
a single cell into a 10 × 10 grid, use `9++`.

`o O` insert a row below or above and start typing in the same column. `go gO` insert a
column to the right or left. `gJ gK` move whole rows down or up.

Hold `Alt` with `h j k l` to exchange the current cell with its neighbor across grids.
The cursor follows the cell. Independent branches carry their subtrees; when a parent and
a child trade places, the grids stay in place. Hold `Alt` with `H J K L` (Alt+Shift and
the direction) to stay in the current grid. Moves stop at the edge instead of wrapping.
A Visual selection moves as a block within its grid and stays selected. For example,
`vjl` selects a 2 × 2 block. Hold Alt and press `l` then `j` to move it right and down.
`Ctrl-Z` undoes the last move, `Ctrl-R` redoes it. A counted move is one undo step.

`g>` moves a row under the cell immediately above, appending to existing children. `g<`
promotes it to just below the parent. Both keep the other columns and the nested grids.
Use `3g>` for three rows or `Vjjg>` to select them first. `Space` cycles the task checkbox.

`>>` groups the current cell under an untitled parent and stays in Normal mode. Press `i`
to name the parent or `e` to enter it. `3>>` adds three levels at once. Use `>` with a
motion to include both endpoints: `>j` groups two cells vertically, `>2l` three horizontally.
`>ir`, `>ic` and `>ig` group a row, a column or the entire grid. `vjl>` groups a 2 × 2 block.
`F9` or `:wrap` groups the selection and immediately starts editing the parent label.

`<<` replaces the parent with its children. From inside, use `E<<`. The children keep their
layout; rows and columns are inserted as needed to avoid overwriting neighbors. `3<<`
removes up to three levels along a chain of single children. A block ends the chain. Parents
with a label, image, note or formula are protected. In Visual mode, `>` groups the selection
and `<` ungroups the selected parents. Each command is one undo step.

`Ctrl-Shift-PgUp` and `Ctrl-Shift-PgDn` change the selected text size without resizing children.

`v` or `Ctrl-V` selects a rectangle, `V` whole rows, `gc` whole columns. `3v` starts with
three adjacent cells, `3V` three rows and `3gc` three columns. Repeat the selection key to
leave Visual mode. `I A` add the same prefix or suffix to selected labels, excluding formulas.

The dot marks the anchor. Motions move the highlighted end. `o` swaps ends and `O` switches
sides of a rectangle. `F` extends the selection to a cell by its hint. With `f`, choosing a
cell in a different grid ends Visual mode and jumps there. `Esc` leaves the cursor at the
active end; `gv` restores the last selection.

`gm` marks the current cell for formatting. Move to another cell, mark more with `gm`,
then use a style, alignment or color on the marked cells and the current one. For example,
`gm2j:bold` followed by Enter makes two nonadjacent cells bold. `gm` on a marked cell
unmarks it; `Esc` clears the group. Shift+Enter on a style or alignment in Actions also
applies it to the selected cells' children.

`d c y` delete, change or copy. Follow with a motion or apply directly to a selection.
Vertical operators span whole rows. `dd cc yy` act on a row. Counts multiply: `2d3d` deletes
six rows. `ir ic ig` address the current row, column or grid: `dic` removes a column and
`yig` copies the grid. A grid retains at least one cell.

`s` changes just the label, keeping children, notes and images. `x` clears the cell including
its children. `p P` put after or before. Rows and columns insert space; a block can use an
empty destination. A Visual selection is replaced only if it fits a whole number of copies.

TEXT EDITING
------------

`Enter` on a label switches to Text mode. On an empty cell it starts insertion. In Text,
`0 ^ $` go to the start, first nonblank or end. `h l` move by character and continue into
the previous or next cell at the edge. `w b e` move by word, `W B E` by whitespace-delimited
word. `w b` can cross labels; selections and operators such as `dw` stay within one label.
A count continues across labels: `10l` moves ten characters and `3w` moves three words.
`f F t T ; ,` find characters. `%` jumps between brackets. `gj gk` move along wrapped lines;
`j k` leave the label and move a row. Enter or `Esc` returns to the grid.

`i a` insert before or after the cursor, at the start or end when entered from the grid.
`I A` insert at the first nonblank character or at the end. `R` overwrites, `r` replaces a
character. `Ctrl-W Ctrl-U` erase the previous word or back to the beginning. `Esc` returns
to the context where insertion began.

In Text, `dw` deletes up to the next word, `ciw` changes a word, `daw` includes adjacent
space. Use `i` or `a` after an operator or `v` to select inside or around paired brackets or
quotes, as in `ci(` or `va"`. A text object also works from the grid, starting at the first
character. `D C Y` act through the end, `x s` on the current character.

`~` toggles case. `gu gU` take a motion or object; `u U` lower or upper case a Visual
selection. `Ctrl-A Ctrl-X` add or subtract a count from the next decimal integer. On a block,
`g` followed by `Ctrl-A` or `Ctrl-X` increases the step for each successive number.

REGISTERS AND REPETITION
------------------------

`Alt-R` shows or hides the register panel on the left. It follows changes across tabs.
Each row shows the key and a miniature of the copied cells, including images, formatting
and nested grids. Large grids show their top left corner. Sizes are columns × rows.
Macros and special registers show text. The latest changes are highlighted.

Click a register to put it after the cursor, or `Shift+click` to put it before. A count
works as with `p` and `P`. In Insert, search and command prompts, clicking inserts the
register's text at the cursor. After `"`, click a register to choose it for the next operator.

`g"`, `:reg` or `:registers` opens the register list with contents and dimensions. Enter
puts the selected register after the cursor, Shift+Enter before. To pick a register before
an operator, press `"` then Tab. In Insert, search and command prompts, `Ctrl-R` followed
by a register name inserts its text. `Ctrl-R` then Tab opens the list instead.

`"a` through `"z` name registers shared across tabs. Uppercase appends: `"ayy` copies a
row, `j"Ayy` adds another, and `"ap` puts both with their children. Text joins end to end;
rows and blocks stack at equal widths, columns join at equal heights. Incompatible appends
leave the original register and the document intact.

`""` is the default register. `"0` keeps the last unnamed yank. `"1` to `"9` hold unnamed
cell deletions and changes, newest first. `"-` keeps deleted label text. After `yydd`,
`"0p` retrieves the copy. `"_dd` deletes a row without changing any register.

`"+` uses the desktop clipboard and `"*` the primary selection on Linux. `".` reads the last
insertion, `"/` the search, `":` the last command and `"%` the current filename. For example,
`/` followed by `Ctrl-R a` searches for the contents of register a.

`.` repeats the last edit. `3.` repeats it three times as one undo step.
For example, `A!` followed by `Esc` and `j.` appends an exclamation
mark to two labels. `qa` records editing keys, `q` stops, `@a` replays and `@@` repeats the
last macro. `qA` appends to macro a. Recording and yanking share named registers: `qa`
replaces a previous yank in a, and `"ayy` replaces a previous macro. `3@a` runs a macro
three times as one undo step. Opening letter hints stops recording because their letters
depend on the current view. Playback stops at a failed motion; it does not run nested
macros, colon commands or file launches.

COMMANDS
--------

`:w [path]` saves the document. Without a name the first save opens the file chooser. `:w!`
allows overwriting. `:q` closes an unchanged document; `:q!` or `ZQ` discards changes. `:wq`
saves and closes; `:x` or `ZZ` writes only if modified. `:wa` saves all tabs.

`:e [path]` opens a file. `:new` opens a tab. `gt gT` switch tabs; `3gt` selects tab three.
`:tabs [words]` selects a tab by number, title or path. With two tabs in the same group,
`:sp` moves the active one below, `:vsplit` to the right. `:only` reunites the groups.
`gf gx` open a file or follow a link. Use Up and Down to recall commands or searches.

`:sort` orders rows by the current column; `:sort!` reverses the order. Select the range
first to restrict the rows. `:s/old/new/` replaces the first literal match per selected cell.
Add `g` for every occurrence, use `:%s/old/new/g` for the entire tree. Substitution skips
formulas.

`:tags [words]` chooses a tag for the selection. `:tag` and `:untag` add or remove a tag.
`:note`, `:link`, `:image`, `:bold`, `:italic`, `:underline`, `:strike`, `:left`, `:center`,
`:right`, `:filter`, `:nofilter`, `:transpose`, `:tree`, `:flatten`, `:split`, `:collapse`,
`:fold`, `:unfold`, `:formula`, `:run` and `:print` invoke the corresponding document actions.
