struct VimPicker : wxDialog {
    struct Item {
        wxString key, label, group, detail;
        int id {0};
        bool operator==(const Item &) const = default;
    };
    vector<Item> items;
    vector<int> matches;
    wxTextCtrl *search;
    struct Results : wxListCtrl {
        VimPicker &picker;
        Results(VimPicker *p)
            : wxListCtrl(
                  p, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                  wxLC_VIRTUAL | wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_NO_HEADER | wxBORDER_NONE),
              picker(*p) {}
        wxString OnGetItemText(long i, long col) const override {
            const auto &row = picker.items[picker.matches[i]];
            return col == 0 ? row.key : col == 1 ? row.label : row.group;
        }
        int OnGetItemImage(long i) const override {
            return GetImages(wxIMAGE_LIST_SMALL)->HasImages() ? picker.matches[i] : -1;
        }
    };
    Results *list;
    wxStaticText *detail, *position;
    int selected {-1};
    bool shift {false};

    VimPicker(wxWindow *parent, const wxString &title, const wxString &query, int mode)
        : wxDialog(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize,
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
        auto *box = new wxBoxSizer(wxVERTICAL);
        int gap = FromDIP(10);
        search = new wxTextCtrl(this, wxID_ANY, query, wxDefaultPosition, wxDefaultSize,
                                wxTE_PROCESS_ENTER);
        search->SetHint(_("Filter by name, key or topic"));
        auto *header = new wxBoxSizer(wxHORIZONTAL);
        header->Add(search, 1, wxALIGN_CENTER_VERTICAL);
        position = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                    wxALIGN_RIGHT | wxST_NO_AUTORESIZE);
        position->SetMinSize({GetTextExtent("9999 / 9999").x, -1});
        header->Add(position, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
        box->Add(header, 0, wxEXPAND | wxALL, gap);
        list = new Results(this);
        list->AppendColumn(_("Keys"));
        list->AppendColumn(title);
        list->AppendColumn(_("Topic"));
        box->Add(list, 1, wxEXPAND | wxLEFT | wxRIGHT, gap);
        detail = new wxStaticText(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                  wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END);
        detail->SetMinSize({1, 3 * detail->GetCharHeight()});
        box->Add(detail, 0, wxEXPAND | wxALL, gap);
        auto hint = mode == A_KEYS ? _("j/k  Move     /  Filter     q  Close")
                    : mode == A_REGISTERS
                        ? _("Enter  Put after     Shift+Enter  Put before     Esc  Cancel")
                        : _("Ctrl-N/P  Move     Tab  List     Enter  Choose     Esc  Cancel");
        box->Add(new wxStaticText(this, wxID_ANY, hint), 0, wxLEFT | wxRIGHT | wxBOTTOM, gap);
        SetSizer(box);
        auto size = FromDIP(wxSize(830, 520));
        size.DecTo(wxDisplay(parent).GetClientArea().GetSize() * 0.9);
        SetClientSize(size);
        CentreOnParent();
        list->Bind(wxEVT_SIZE, [this](wxSizeEvent &e) {
            int w = max(1, list->GetClientSize().x - FromDIP(20));
            list->SetColumnWidth(0, min(w / 4, FromDIP(174)));
            list->SetColumnWidth(2, w / 4);
            list->SetColumnWidth(1, w - list->GetColumnWidth(0) - list->GetColumnWidth(2));
            e.Skip();
        });
        Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent &e) {
            int k = e.GetKeyCode();
            bool ctrl = e.ControlDown(), browsing = !search->HasFocus();
            int page = max(1, list->GetCountPerPage() - 1);
            if (k == WXK_ESCAPE || (ctrl && (k == 'C' || k == '[')) || (browsing && k == 'Q')) {
                EndModal(wxID_CANCEL);
            } else if (k == WXK_RETURN || k == WXK_NUMPAD_ENTER) {
                shift = e.ShiftDown();
                if (selected >= 0) { EndModal(wxID_OK); }
            } else if (k == WXK_TAB || (browsing && k == '/')) {
                if (browsing) {
                    search->SetFocus();
                    search->SelectAll();
                } else {
                    list->SetFocus();
                }
            } else if (k == WXK_DOWN || (ctrl && k == 'N') || (browsing && k == 'J')) {
                Select(selected + 1);
            } else if (k == WXK_UP || (ctrl && k == 'P') || (browsing && k == 'K')) {
                Select(selected - 1);
            } else if (k == WXK_PAGEDOWN || (ctrl && k == 'D')) {
                Select(min(int(matches.size()) - 1, selected + page));
            } else if (k == WXK_PAGEUP || (ctrl && k == 'U' && browsing)) {
                Select(max(0, selected - page));
            } else if (browsing && k == 'G') {
                Select(e.ShiftDown() ? int(matches.size()) - 1 : 0);
            } else if (ctrl && k == 'U') {
                search->Clear();
            } else {
                e.Skip();
            }
        });
        list->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent &e) {
            selected = e.GetIndex();
            if (selected < 0 || selected >= matches.size()) { return; }
            const auto &row = items[matches[selected]];
            position->SetLabel(wxString::Format("%d / %d", selected + 1, int(matches.size())));
            auto title = row.group.empty() ? row.label : row.group + "   " + row.label;
            detail->SetLabelText(row.detail.empty() ? title : row.detail);
            detail->Wrap(max(1, GetClientSize().x - FromDIP(24)));
        });
        list->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this](wxListEvent &) { EndModal(wxID_OK); });
        search->Bind(wxEVT_TEXT, [this](wxCommandEvent &) { Filter(); });
        search->SetInsertionPointEnd();
        (mode == A_KEYS ? static_cast<wxWindow *>(list) : search)->SetFocus();
    }

    void Select(int index) {
        if (matches.empty()) { return; }
        if (index < 0) { index = matches.size() - 1; }
        if (index >= matches.size()) { index = 0; }
        selected = index;
        auto state = wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED;
        list->SetItemState(index, state, state);
        list->EnsureVisible(index);
    }

    void Filter() {
        auto term = search->GetValue().Trim().Trim(false);
        auto words = wxStringTokenize(term.Lower());
        vector<int> keys, other, extra;
        list->Freeze();
        list->SetItemCount(0);
        matches.clear();
        loopv(i, items) {
            auto &row = items[i];
            if (term.empty() || row.key == term || row.key == "\"" + term ||
                (!row.id && (" " + row.key + " ").Contains(" " + term + " "))) {
                matches.push_back(i);
                continue;
            }
            auto compact = row.key;
            if (!row.id) { compact.Replace(" ", ""); }
            if (compact == term || row.key.StartsWith(term) || row.label.CmpNoCase(term) == 0 ||
                row.group.CmpNoCase(term) == 0) {
                keys.push_back(i);
                continue;
            }
            auto text = (row.label + " " + row.key + " " + row.group).Lower();
            if (ranges::all_of(words, [&](auto &w) { return text.Contains(w); })) {
                other.push_back(i);
            } else if (!row.detail.empty()) {
                text += " " + row.detail.Lower();
                if (ranges::all_of(words, [&](auto &w) { return text.Contains(w); })) {
                    extra.push_back(i);
                }
            }
        }
        for (auto part : {&keys, &other, &extra}) {
            matches.insert(matches.end(), part->begin(), part->end());
        }
        selected = -1;
        list->SetItemCount(matches.size());
        if (matches.empty()) {
            position->SetLabel("0");
            detail->SetLabelText(_("No matches for search."));
        }
        Select(0);
        list->Thaw();
    }

    static vector<Item> Registers(Vim &vim, const wxString *clipboard = nullptr) {
        vector<Item> items;
        for (int name : string_view("\"0123456789-abcdefghijklmnopqrstuvwxyz.:/%+*")) {
            wxString type, preview;
            auto it = sys->registers.find(name);
            if (name == '+' || name == '*') {
                type = name == '+' ? _("Clipboard") : _("Primary selection");
                preview = clipboard ? clipboard[name == '*'] : vim.RegisterText(name).Left(240);
                Text::FilterControls(preview);
                if (clipboard && preview.empty()) { continue; }
            } else if (it != sys->registers.end() && it->second.value->grid) {
                auto &r = it->second;
                auto &grid = *r.value->grid;
                type = r.shape == Vim::Rows      ? _("Rows")
                       : r.shape == Vim::Columns ? _("Columns")
                                                 : _("Cells");
                type << "   " << grid.xs << " × " << grid.ys;
                loopv(i, grid.cells) {
                    auto &cell = grid.cells[i];
                    if (preview.size() > 120) {
                        preview += "…";
                        break;
                    }
                    if (i) { preview << "  ·  "; }
                    preview << cell->text.t.Left(120);
                    if (cell->grid) { preview << " […]"; }
                }
            } else {
                preview = vim.RegisterText(name, 240).Left(240);
                if (preview.empty()) { continue; }
                type = name == '%'                  ? _("File")
                       : name == '.'                ? _("Insertion")
                       : name == ':'                ? _("Command")
                       : name == '/'                ? _("Search")
                       : sys->macros.contains(name) ? _("Macro")
                                                    : _("Text");
            }
            items.push_back({wxString('"') + wxUniChar(name), preview, type, {}, name});
        }
        return items;
    }

    void Actions(TSFrame &frame) {
        auto *bar = frame.GetMenuBar();
        frame.UpdateWindowUI();
        set<int> seen;
        auto collect = [&](auto &self, wxMenu *menu, const wxString &path) -> void {
            for (auto *item : menu->GetMenuItems()) {
                if (item->IsSeparator() || !item->IsEnabled()) { continue; }
                auto label = item->GetItemLabelText();
                if (auto *sub = item->GetSubMenu()) {
                    self(self, sub, path + " / " + label);
                    continue;
                }
                int id = item->GetId();
                if (id == A_ACTIONS) { continue; }
                seen.insert(id);
                auto key = item->GetItemLabel().AfterFirst('\t');
                if (id == A_KEYS) { key = ":help"; }
                if (id == A_CELLS) { key = "gs"; }
                if (id == A_REGISTERS) { key = "g\""; }
                if (id == A_TAGS) { key = ":tags"; }
                if (id == wxID_FIND) { key = "/"; }
                if (id == wxID_OPEN) { key = ":e"; }
                if (id == wxID_PASTE) { key = "\"+p"; }
                if (id == wxID_REDO) { key = "Ctrl-R"; }
                if (id == A_TABS) { key = ":tabs"; }
                if (auto it = Vim::actions.find(id); it != Vim::actions.end()) {
                    key = ":" + it->second;
                }
                if (id == wxID_SELECTALL || id == wxID_CUT) { key.clear(); }
                if (item->IsCheckable() && item->IsChecked()) { label.Prepend("•  "); }
                items.push_back({key, label, path, item->GetHelp(), id});
            }
        };
        loop(i, bar->GetMenuCount()) {
            collect(collect, bar->GetMenu(i), bar->GetMenuLabelText(i));
        }
        for (auto &tool : frame.toolbaricons) {
            if (seen.insert(tool.action).second) {
                items.push_back({{},
                                 tool.toolbar->GetToolShortHelp(tool.action),
                                 _("Toolbar"),
                                 {},
                                 tool.action});
            }
        }
        items.push_back({{}, _("Formula bar"), _("Toolbar"), {}, A_FORMULABAR});
    }

    void Guide() {
        auto group = _("Basics");
        auto add = [&](const wxString &keys, const wxString &label, const wxString &example = {}) {
            items.push_back({keys, label, group, example});
        };
        add("h j k l", _("Move left, down, up, right"),
            _("Follow the layout across grids. If children are below, j enters and k returns. If "
              "they are on the right, use l and h. 3j takes three steps."));
        add("H J K L", _("Move within the current grid"),
            _("J goes down one row without entering children. At the edge, wrap on the same axis. "
              "Visual selections and operators stop at the edge."));
        add("i   a   Esc", _("Write at the start or end of a label"),
            _("iMilk, Enter, Bread, Esc: write two rows. Tab fills a row instead. On an occupied "
              "cell typing stops."));
        add("Enter", _("Edit a label one word at a time"),
            _("Enter, w, ciw, type a replacement, Esc. Esc again returns to the grid. On an empty "
              "cell Enter starts typing."));
        add("Shift+Enter", _("Start a child grid"),
            _("Type a heading, Shift+Enter, type a child, Esc. Use o for a sibling. E returns to "
              "the heading, e to the child."));
        add("Ctrl-C   u   Ctrl-R", _("Cancel insertion, undo, redo"),
            _("Ctrl-C while typing also removes the new row or column. Esc keeps the change. In "
              "Visual mode u changes case."));
        add("\\   :actions", _("Run any menu action"),
            _("Type words in any order. Ctrl-N/P moves through matches, Enter runs one. Tab "
              "switches to j/k navigation. Esc cancels."));
        add("F1   :help", _("Search this guide without running actions"),
            _("Try :help ciw or :help gg. In the list press / to filter, Tab to return, j/k to "
              "move, g/G for first/last and q to leave."));
        group = _("Navigation");
        add("e   E   gL   gH", _("Last child, parent, deepest child, root"),
            _("e enters a grid, even when folded. E returns to the parent. Use 2E to go up two "
              "levels. Neither creates cells."));
        add("w b   ]] [[   gj gk", _("Next or previous occupied cell in the tree"),
            _("Walk the visible tree in reading order. Skip closed branches, empty cells and "
              "filtered labels."));
        add("W B", _("Next or previous occupied cell in this grid"),
            _("W skips empty cells and children. Use w instead to include visible children."));
        add("t T", _("Next or previous cell in row order"),
            _("Include empty cells. 3t advances three cells. In Insert, Tab and Shift+Tab still "
              "move between cells."));
        add("f F", _("Jump by letter hints"),
            _("f marks visible cells across grids. F stays in this grid. Type the letters on the "
              "target. Backspace corrects a letter; Esc cancels. Ctrl-O jumps back."));
        add("0   ^   $", _("First, first occupied, last column"));
        add("gg   G   :5", _("First or last cell in the document"),
            _("5G and 5gg go to row five of the root grid. :5 stays in this grid. Ctrl-O returns "
              "to the previous position."));
        add("gs   :cells", _("Jump by label or parent name"),
            _("Search the entire document, including folds. Ctrl-O returns to the starting cell."));
        add("ma   'a   ''", _("Mark a cell, visit it, jump back"),
            _("Use letters a to z. Each document has its own marks."));
        add("Ctrl-O   Ctrl-I", _("Back and forward through jumps"));
        add("gi", _("Resume the last insertion"));
        add("]f [f   ]t [t   ; ,", _("Find a label in the row, stop short or repeat"),
            _("]fa finds the next label starting with a, [fa the previous one. ]t and [t stop one "
              "cell short. Repeat with ; or reverse with ,"));
        add("Ctrl-D/U   Ctrl-F/B", _("Half page or whole page down/up"));
        add("zt   zz   zb", _("Scroll to top, middle or bottom"));
        add("Ctrl-M", _("Show or hide the minimap"),
            _("Drag to preview cells, release to jump. Shift+click extends a selection in the same "
              "grid. Ctrl-O jumps back."));
        add("Tab   Shift+Tab   zi zu", _("Zoom in or out"),
            _("Tab zooms toward the selected grid. Shift+Tab zooms out one level. Zoom leaves font "
              "sizes unchanged."));
        add("za   zo   zc", _("Toggle, open or close a fold"));
        add("zM   zR", _("Close or open all folds in this grid"));
        group = _("Structure");
        add("+h +j +k +l   ++", _("Insert columns, rows or both"),
            _("10+l adds ten columns on the right. 10+j adds ten rows below. 10++ does both."));
        add("o O   go gO", _("New row below/above or column right/left"),
            _("3o inserts three rows. Start typing immediately, or Ctrl-C to cancel."));
        add("Alt+h Alt+j Alt+k Alt+l", _("Swap cells across grids"),
            _("Hold Alt and move. The cursor follows the cell. Separate branches move with their "
              "children. A parent and its child exchange places without moving their grids."));
        add("Alt+H Alt+J Alt+K Alt+L", _("Swap cells within the current grid"),
            _("Use Alt+Shift+j to move a cell down one row. Moving cells never wraps. A selected "
              "block stays in its grid."));
        add("g>   g<", _("Indent or promote rows with their children"),
            _("Vjjg> moves three rows under the cell above. g< moves a row just below its "
              "parent."));
        add("gJ   gK", _("Move rows down or up"));
        add(">>   >j   >ig", _("Group cells under an untitled parent"),
            _(">j groups two cells vertically. >ig groups the grid. vjl> groups a 2 × 2 block. "
              "3>> adds three levels. Use i to name the parent."));
        add("<<   <", _("Replace empty parents with their children"),
            _("E<< ungroups from inside. 3<< removes up to three nested parents. In Visual mode "
              "use > or < once."));
        add("F9   :wrap", _("Wrap a block and name its parent"));
        add("Ctrl-Shift-PgUp/PgDn", _("Increase or decrease the selected font size"));
        add("Space   :check", _("Add, tick or remove a checkbox"));
        add("v   V   gc   Ctrl-V", _("Select cells, rows or columns"),
            _("vjl selects a 2 × 2 block. Vj selects two rows. 3gc selects three columns."));
        add("gm", _("Mark separate cells for styling"),
            _("gm, move to another cell, then :bold. Use gm again to mark more cells. Esc clears "
              "the group. Shift+Enter on a style or alignment in Actions includes children."));
        add("o O   gv", _("Change the active corner or restore a selection"),
            _("o swaps ends. O switches sides of a rectangle. F extends to a cell by its hint. Esc "
              "leaves the cursor at the active end. gv restores the selection."));
        add("Alt+hjkl   Ctrl-Z/R", _("Move a Visual selection as a block"),
            _("Keep moving with Alt held. The block stops at the grid edge and stays selected. "
              "Ctrl-Z undoes a move and Ctrl-R redoes it."));
        add("I   A", _("Prefix or suffix selected labels"),
            _("VjA! then Esc appends ! to two rows. Formulas are skipped."));
        add("d   c   y", _("Delete, change, yank"),
            _("Apply to a selection or follow with a motion. dG deletes through the last row. 2d3d "
              "deletes six rows."));
        add("dd   cc   yy", _("Delete, change or yank whole rows"));
        add("ir   ic   ig", _("Row, column or grid objects"),
            _("dic removes a column. yig copies the whole grid. vir selects a row."));
        add("s   x   X", _("Replace label, clear cell or clear left"),
            _("s keeps notes, images and children. x clears the cell including its subtree."));
        add("Ctrl-A   Ctrl-X", _("Increase or decrease a number"),
            _("5 Ctrl-A adds five. On a selection, g Ctrl-A adds 1, 2, 3… to successive numbers."));
        group = _("Text");
        add("i a   I A   R r", _("Insert, append or replace"),
            _("In Text, i/a insert before/after the cursor. I/A jump to first nonblank/end. R "
              "overwrites, r replaces one character."));
        add("w b e   W B E", _("Next word, previous word or word end"),
            _("Uppercase motions use whitespace as the only separator. dw deletes up to the next "
              "word."));
        add("f F   t T   ; ,", _("Find a character, stop short or repeat"),
            _("In Text mode fa finds the next a in the label. Fa searches backwards."));
        add("ciw   daw   yiW", _("Change, delete or copy a word"),
            _("iw selects the word. aw includes adjacent space. Text objects also work from the "
              "grid at the start of a label."));
        add("ci(   di[   va\"   %", _("Paired brackets and quotes"),
            _("ci( changes text inside parentheses. va\" includes both quotes. % jumps to the "
              "matching bracket."));
        add("gj   gk   j   k", _("Wrapped line or adjacent row"),
            _("gj/gk stay in the label. j/k return to the grid and change rows."));
        add("D   C   Y", _("Delete, change or yank through the end"));
        add("~   gu   gU", _("Toggle, lower or upper case"),
            _("gUiw capitalizes a word. In Visual use u or U."));
        add("Ctrl-W   Ctrl-U", _("Erase a word or back to the start"));
        group = _("Registers");
        add("Alt-R", _("Show or hide the register panel"),
            _("Click to put after, Shift+click to put before. While typing, insert text."));
        add("g\"   :reg", _("Inspect registers and choose one to put"),
            _("Enter puts after, Shift+Enter before. Use :reg a to find a. A macro is shown as "
              "keystrokes, not executed."));
        add("p   P", _("Put after or before"),
            _("Rows and columns make space. Select a block to fill it with copies. In Text mode "
              "put inserts text."));
        add("\"a   \"A", _("Named register: replace or append"),
            _("\"ayy copies a row, \"Ayy appends another. \"ap puts both. Use matching dimensions "
              "and types."));
        add("\"0   \"1–9   \"-", _("Last yank, deletion history, deleted text"),
            _("After yy and dd use \"0p for the copy and \"1p for the deletion. \"2p retrieves the "
              "previous deletion."));
        add("\"+   \"*   \"_", _("Clipboard, primary selection, discard"),
            _("\"+yy copies to the desktop. \"*p puts the primary selection on Linux. \"_dd "
              "deletes without changing registers."));
        add("\".   \"/   \":   \"%", _("Last insertion, search, command or filename"));
        add("Ctrl-R   \" Tab", _("Read a register while typing"),
            _("In Insert or on the command line, Ctrl-R a inserts register a. Ctrl-R Tab lets you "
              "choose. In Normal use \" Tab then an operator or p."));
        add(".", _("Repeat the last edit"),
            _("A! then Esc, j. appends ! to this row and the next."));
        add("qa   q   @a   @@", _("Record, stop, play or repeat a macro"),
            _("qaA! Esc j q records an edit and a move. 3@a repeats it three times as one undo "
              "step. qA appends. Macros share named registers."));
        group = _("Commands");
        add("/   ?   n   N", _("Search forward/backward and repeat"),
            _("Preview while typing. Enter accepts; Esc restores the view. :noh hides "
              "highlights."));
        add("*   #", _("Search for this label or word"));
        add(":s/old/new/g", _("Replace in the selection"),
            _("Omit g for only the first match. :%s/old/new/g replaces throughout the tree, "
              "skipping formulas."));
        add(":sort   :sort!", _("Sort rows by this column"),
            _("Select a range to limit which rows move. ! reverses the order."));
        add(":note   :link   :image", _("Edit a note, hyperlink or image"));
        add(":tag   :untag   :tags", _("Add, remove or choose a tag"));
        add(":filter   :nofilter", _("Show search matches or remove the filter"));
        add(":transpose   :tree", _("Transpose or build a hierarchy"));
        add(":flatten   :split", _("Flatten a tree or split a label"));
        add(":bold   :italic", _("Toggle bold or italic"));
        add(":w   :w!   :wa", _("Save, overwrite or save all tabs"),
            _("Use :w notes.cts to choose a filename. :w! allows replacing an existing file."));
        add(":q   :q!   :wq   ZZ", _("Close, discard or save and close"),
            _("ZZ or :x saves only when modified. ZQ or :q! discards unsaved changes."));
        add(":tabs   :sp   :vsplit   :only", _("Find, split or reunite tabs"),
            _("With two tabs in one group, :vsplit moves the active one to the right, :sp below. "
              ":only brings them back together without closing any."));
        add(":e   :new   gt   gT", _("Open, create or switch tabs"),
            _("Use :e path.cts to open a file, 3gt for tab three, gf for a file in the cell and gx "
              "for a link."));
        add(":   Tab   Ctrl-P/N", _("Search actions or recall command history"),
            _("Type a few words after : and press Tab to find menu actions. Up/Down recalls "
              "previous commands or searches."));
    }

    int Choose() {
        Filter();
        if (ShowModal() != wxID_OK || selected < 0 || selected >= matches.size()) { return -1; }
        return items[matches[selected]].id;
    }
};
