struct Vim {
    Document &doc;
    Selection &s;
    enum Mode { Normal, Insert, Replace, Visual, Rows, Columns } mode {Normal};
    enum KeyCode {
        Left = -1,
        Right = -2,
        Up = -3,
        Down = -4,
        Home = -5,
        End = -6,
        BackTab = -7,
        Child = -8,
        Forward = -9
    };
    bool returntext {false};
    bool quit {false};
    wxRect preview;
    struct Target {
        Selection cell;
        wxRect rect;
        wxString keys;
    };
    vector<Target> hints;
    int hintlayout {0};
    wxPoint oldview;
    wxString oldsearch;
    bool oldhighlight {false};
    bool failed {false};
    bool reverse {false};
    wxString message, prompt, pending;
    vector<wxString> history;
    int caret {0}, historypos {0}, picker {0}, insertstart {-1};
    wxString query;
    int count {0}, multiplier {0}, op {0}, prefix {0}, reg {'"'};
    int findkey {0}, target {0};
    int ax {0}, ay {0}, x {0}, y {0};
    vector<int> sequence, repeat;
    bool changed {false}, replaying {false}, recordable {false}, repeattext {false};
    uint64_t serial {0};
    struct Place {
        uint64_t mark {0};
        vector<wxPoint> path;
        int cursor {-1};
        bool operator==(const Place &) const = default;
    };
    map<int, Place> marks;
    vector<Place> back, forward;
    Place lastvisual;
    Mode lastmode {Visual};
    int lastx {0}, lasty {0};
    int recording {0}, lastmacro {0};
    bool playing {false}, insertingreg {false}, startedtext {false}, direct {false};
    Selection fill;
    wxString original;
    bool prepend {false};

    wxString Hint() const {
        if (!hints.empty()) {
            return _("Type the letters on a cell   Backspace: correct   Esc: cancel");
        }
        if (insertingreg || prefix == '"') { return _("a–z  0–9  +  *  _    Tab: registers"); }
        if (prefix == 'g') {
            return _("gg top   gs jump   gJ/K move rows   g>/< nest/promote   F1 more");
        }
        if (prefix == 'z') {
            return _("a toggle   o open   c close   R/M all   i/u zoom   z center");
        }
        if (prefix == '[' || prefix == ']') {
            return _("[[ / ]] walk tree   [f / ]f find label   [t / ]t stop short");
        }
        if (prefix == 'f' || prefix == 'F' || prefix == 't' || prefix == 'T') {
            return _("Type a character to find");
        }
        if (Grouping()) { return _(">> group   << ungroup   ir row   ic column   ig grid"); }
        if (prefix == 'q' || prefix == '@') { return _("a–z macro   A–Z append   @@ repeat"); }
        if (prefix == 'i' || prefix == 'a') {
            return _("w word   ( [ { pairs   r row   c column   g grid");
        }
        if (op == 'd' || op == 'c' || op == 'y') {
            return _("Motion or object:  w   $   gg   G   iw   i(   ir   ic   ig");
        }
        return {};
    }

    bool Typing() const { return mode == Insert || mode == Replace; }
    bool Selecting() const { return mode >= Visual; }
    bool Grouping() const { return op == '>' || op == '<'; }
    wxString Status() const {
        if (!prompt.empty()) {
            return prompt.Left(caret) + (insertingreg ? "\"" : "|") + prompt.Mid(caret);
        }
        wxString name = mode == Insert    ? _("INSERT")
                        : mode == Replace ? _("REPLACE")
                        : mode == Rows    ? _("VISUAL ROW")
                        : mode == Columns ? _("VISUAL COLUMN")
                        : mode == Visual  ? _("VISUAL")
                        : s.TextEdit()    ? _("TEXT")
                                          : _("NORMAL");
        if (recording) { name << "  @" << wxUniChar(recording); }
        if (insertingreg) { name << "  \""; }
        if (!pending.empty()) { name << "  " << pending; }
        return name;
    }

    void Error(const wxString &why) {
        failed = true;
        message = why;
    }

    void Reset() {
        if (!hints.empty()) {
            hints.clear();
            doc.canvas->Refresh();
        }
        count = multiplier = op = prefix = 0;
        reg = '"';
        pending.clear();
    }

    void External() {
        Reset();
        if (!prompt.empty()) { Prompt(27); }
        sequence.clear();
        fill = {};
        insertstart = -1;
        changed = returntext = insertingreg = direct = false;
        mode = s.TextEdit() ? Insert : Normal;
        if (s.TextEdit() && s.cursor != s.cursorend) {
            mode = Visual;
            ay = y = s.y;
            ax = s.cursor;
            x = s.cursorend - 1;
        } else if (s.grid && !s.Thin() && !s.GetCell()) {
            mode = Visual;
            ax = s.x;
            ay = s.y;
            x = ax + s.xs - 1;
            y = ay + s.ys - 1;
            auto &start = doc.begindrag;
            if (start.grid == s.grid && start.xs == 1 && start.ys == 1 && start.IsInside(s)) {
                if (start.x == x) { swap(ax, x); }
                if (start.y == y) { swap(ay, y); }
            }
        }
    }

    Place Here() {
        Place pos;
        if (auto *c = s.GetFirst()) {
            if (!c->mark) { c->mark = ++serial; }
            pos.mark = c->mark;
        }
        if (s.TextEdit()) { pos.cursor = s.cursor; }
        for (auto p = s; p.grid; p = p.grid->cell->parent->grid->FindCell(p.grid->cell)) {
            pos.path.emplace_back(p.x, p.y);
            if (!p.grid->cell->parent) { break; }
            if (p.GetCell()) { p.grid->lastchild = pos.path.back(); }
        }
        return pos;
    }

    void Remember(Place pos) {
        if (pos.path.empty()) { return; }
        forward.clear();
        if (!back.empty() && back.back() == pos) { return; }
        if (back.size() == 100) { back.erase(back.begin()); }
        back.push_back(std::move(pos));
    }

    bool Jump(const Place &pos, bool save = true) {
        auto *c = doc.root.get();
        for (auto i = pos.path.rbegin(); i != pos.path.rend(); ++i) {
            if (!c->grid || i->x >= c->grid->xs || i->y >= c->grid->ys) {
                c = nullptr;
                break;
            }
            c = c->grid->C(i->x, i->y).get();
        }
        if (pos.mark && (!c || c->mark != pos.mark)) {
            doc.root->ForCells(true, [&](Cell *candidate) {
                if (candidate->mark == pos.mark) { c = candidate; }
            });
        }
        if (!c || !c->parent) { return false; }
        if (save) { Remember(Here()); }
        Finish();
        mode = Normal;
        doc.SetSelect(c->parent->grid->FindCell(c));
        if (!doc.multisel.empty()) { doc.multiselanchor = s; }
        doc.ScrollOrZoom(true);
        if (!s.GetCell()) { Select(s.x, s.y); }
        if (pos.cursor >= 0) {
            s.EnterEdit(&doc);
            doc.OnIdle();
            Cursor(pos.cursor);
        }
        return true;
    }

    void ShowHints(int k) {
        Reset();
        sequence.clear();
        doc.UpdateViewport();
        hintlayout = doc.layouts;
        auto view = doc.canvas->GetClientRect();
        double scale = doc.currentviewscale;
        int dx = doc.centerx - doc.scrollx, dy = doc.centery - doc.scrolly;
        auto collect = [&](auto &self, const shared_ptr<Grid> &grid) -> void {
            int bx = grid->cell->GetX(&doc), by = grid->cell->GetY(&doc);
            auto [x0, x1, y0, y1] = grid->OverlappingCells(
                int(-dx / scale) - bx, int((view.width - dx) / scale) - bx + 1,
                int(-dy / scale) - by, int((view.height - dy) / scale) - by + 1);
            for (int j = y0; j < y1; ++j)
                for (int i = x0; i < x1; ++i) {
                    auto &c = grid->C(i, j);
                    if (c->tiny) { continue; }
                    bool children = c->GridShown(&doc);
                    if (!c->text.filtered && !(grid == s.grid && i == x && j == y)) {
                        wxRect r(dx + lround((bx + c->ox) * scale),
                                 dy + lround((by + c->oy) * scale), lround(c->sx * scale),
                                 lround(c->sy * scale));
                        if (children && c->HasHeader()) {
                            r.y += lround(c->ycenteroff * scale);
                            r.height = lround((c->tys + 2 * g_margin_extra) * scale);
                            if (!c->verticaltextandgrid) { r.width = lround(c->txs * scale); }
                        }
                        r.Intersect(view);
                        if (r.width >= 5 && r.height >= 5) {
                            hints.push_back({{grid, i, j, 1, 1}, r, {}});
                        }
                    }
                    if (children && k == 'f') { self(self, c->grid); }
                }
        };
        collect(collect, k == 'F' ? s.grid : doc.currentdrawroot->grid);
        if (hints.empty()) { return Error(_("No other visible cells.")); }
        static constexpr string_view letters = "ASDFGHJKLQWERTYUIOPZXCVBNM";
        int base = letters.size(), digits = 1, capacity = base;
        while (capacity < hints.size()) {
            capacity *= base;
            ++digits;
        }
        int shorter = digits == 1 ? 0 : (capacity - int(hints.size())) / (base - 1);
        loopv(i, hints) {
            int code = i < shorter ? i : i + shorter * (base - 1);
            loop(j, digits - (i < shorter)) {
                hints[i].keys.Prepend(letters[code % base]);
                code /= base;
            }
        }
        pending = wxUniChar(k);
        doc.canvas->Refresh();
    }

    void HintKey(int k) {
        if (k == 27 || k == 3 || doc.layouts != hintlayout) { return Reset(); }
        if (k == 8) {
            if (pending.size() == 1) { return Reset(); }
            pending.RemoveLast();
            return doc.canvas->Refresh();
        }
        if (k >= 'a' && k <= 'z') { k -= 'a' - 'A'; }
        if (k < 'A' || k > 'Z') { return; }
        auto typed = pending.Mid(1) + wxUniChar(k);
        for (auto &hint : hints) {
            if (!hint.keys.StartsWith(typed)) { continue; }
            if (hint.keys != typed) {
                pending << wxUniChar(k);
                return doc.canvas->Refresh();
            }
            auto dest = hint.cell;
            Reset();
            if (Selecting() && dest.grid == s.grid) {
                Select(dest.x, dest.y);
            } else {
                Remember(Here());
                mode = Normal;
                doc.SetSelect(dest);
                if (!doc.multisel.empty()) { doc.multiselanchor = s; }
            }
            doc.ScrollIfSelectionOutOfView();
            sys->frame->UpdateStatus(s, true);
            return;
        }
        message = _("No matching hint.");
    }

    void Select(int cx, int cy) {
        auto g = s.grid;
        x = clamp(cx, 0, g->xs - 1);
        y = clamp(cy, 0, g->ys - 1);
        if (s.TextEdit()) { s.ExitEdit(&doc); }
        ax = Selecting() ? clamp(ax, 0, g->xs - 1) : x;
        ay = Selecting() ? clamp(ay, 0, g->ys - 1) : y;
        doc.SetSelect({g, mode == Rows ? 0 : min(ax, x), mode == Columns ? 0 : min(ay, y),
                       mode == Rows ? g->xs : abs(x - ax) + 1,
                       mode == Columns ? g->ys : abs(y - ay) + 1});
        s.firstdx = sign(x - ax);
        s.firstdy = sign(y - ay);
    }

    void Cursor(int pos) {
        x = clamp(pos, 0, max(0, s.MaxCursor() - 1));
        if (Selecting()) {
            ax = clamp(ax, 0, max(0, s.MaxCursor() - 1));
            s.cursor = min(ax, x);
            s.cursorend = min(s.MaxCursor(), max(ax, x) + 1);
        } else {
            s.cursor = s.cursorend = x;
        }
        s.leadingcursor = -1;
    }

    void Finish() {
        if (!s.TextEdit()) { return; }
        if (Selecting()) { mode = Normal; }
        s.ExitEdit(&doc);
        doc.OnIdle();
    }

    wxString RegisterText(int name, size_t limit = wxString::npos) const {
        if (name == '%') { return doc.filename; }
        if (name == ':') { return sys->lastcommand; }
        if (name == '.') { return sys->lastinsert; }
        if (name == '/') { return sys->frame->filter->GetValue(); }
        if (name == '+' || name == '*') {
            wxTextDataObject data;
            wxTheClipboard->UsePrimarySelection(name == '*');
            if (wxTheClipboard->Open()) {
                wxTheClipboard->GetData(data);
                wxTheClipboard->Close();
            }
            wxTheClipboard->UsePrimarySelection(false);
            return data.GetText();
        }
        if (name >= 'A' && name <= 'Z') { name += 'a' - 'A'; }
        if (auto it = sys->macros.find(name); it != sys->macros.end()) {
            wxString keys;
            for (int key : it->second) {
                if (keys.size() >= limit) { break; }
                if (key == 27) {
                    keys << "<Esc>";
                } else if (key == '\r') {
                    keys << "<CR>";
                } else if (key == '\t') {
                    keys << "<Tab>";
                } else if (key < Forward) {
                    keys << "<Alt-" << wxUniChar(-key) << ">";
                } else if (key < 0) {
                    static const char *names[] = {"<Left>", "<Right>", "<Up>",   "<Down>", "<Home>",
                                                  "<End>",  "<S-Tab>", "<S-CR>", "<C-I>"};
                    keys << names[-key - 1];
                } else if (key < 32) {
                    keys << "^" << wxUniChar(key + '@');
                } else if (key == 127) {
                    keys << "<Del>";
                } else {
                    keys << wxUniChar(key);
                }
            }
            return keys;
        }
        auto it = sys->registers.find(name);
        if (it == sys->registers.end()) { return {}; }
        auto &v = *it->second.value;
        if (!v.grid) { return v.text.t; }
        auto value =
            v.grid->ConvertToText(v.grid->SelectAll(), 0, A_EXPTSV, &doc, false, doc.root.get());
        while (value.EndsWith("\n") || value.EndsWith("\r")) { value.RemoveLast(); }
        return value;
    }

    void Type(int k) {
        auto *cell = s.GetCell();
        if (!cell) { return Error(doc.OneCell()); }
        if (k == 3) {
            bool revert = changed && doc.modified;
            insertstart = -1;
            changed = recordable = insertingreg = false;
            fill = {};
            mode = Normal;
            Finish();
            if (revert) { Command('u'); }
            return;
        }
        if (insertstart < 0) { insertstart = s.cursor; }
        if (insertingreg) {
            insertingreg = false;
            if (k == 27) { return; }
            auto value = RegisterText(k);
            if (value.empty()) { return Error(_("Empty register.")); }
            cell->AddUndo(&doc, true);
            doc.PasteSingleText(cell, value);
            doc.UpdateLayout();
            doc.canvas->Refresh();
            return;
        }
        if (k == 18) {
            insertingreg = true;
            return;
        }
        if (k == 27 || k == '\r' || k == '\t' || k == BackTab || k == Up || k == Down ||
            k == Child) {
            if (changed) {
                marks['^'] = Here();
                if (s.cursor > insertstart) {
                    sys->lastinsert = cell->text.t.Mid(insertstart, s.cursor - insertstart);
                    sys->frame->UpdateRegisters();
                }
            }
            insertstart = -1;
            mode = Normal;
            if (fill.grid) {
                auto &t = cell->text.t;
                wxString addition;
                bool valid =
                    prepend ? t.EndsWith(original, &addition) : t.StartsWith(original, &addition);
                if (valid && !addition.empty()) {
                    fill.grid->cell->AddUndo(&doc, fill, false);
                    loop(j, fill.ys) loop(i, fill.xs) {
                        auto &c = fill.grid->C(fill.x + i, fill.y + j);
                        if (c.get() == cell || c->formula) { continue; }
                        c->text.InsertText(prepend ? 0 : c->text.t.size(), addition);
                        c->text.WasEdited();
                        c->ResetLayout();
                        doc.EndFormulaEdit(c.get(), false);
                    }
                }
                fill = {};
            }
            if (returntext && k == 27) { return Cursor(s.cursor - 1); }
            Finish();
            if (k == Child) {
                doc.undogroup = 1;
                changed = false;
                sequence = {Child};
                startedtext = false;
                return Branch(Child, 1);
            }
            if (k != 27) {
                x = s.x;
                y = s.y;
                Motion(k == Up     ? 'k'
                       : k == Down ? 'j'
                       : k == '\r' ? 'J'
                       : k == '\t' ? 't'
                                   : 'T',
                       1);
            }
            auto *next = s.GetCell();
            if ((k == '\t' || k == BackTab || k == '\r') && next && next != cell &&
                !next->HasContent() && !next->formula && next->note.empty()) {
                if (changed && recordable && !replaying) {
                    sequence.back() = 27;
                    repeat = std::move(sequence);
                    repeattext = startedtext;
                }
                changed = returntext = startedtext = false;
                sequence = {'i'};
                mode = Insert;
                s.EnterEdit(&doc);
            }
            return;
        }
        if (k < 0) {
            auto pos = k == Home ? 0
                       : k == End
                           ? s.MaxCursor()
                           : clamp(s.cursor + (k == Left ? -1 : k == Right), 0, s.MaxCursor());
            insertstart = s.cursor = s.cursorend = pos;
            return;
        }
        if (k == 23 || k == 21) {
            s.cursor = k == 21 ? 0 : Word(cell->text.t, s.cursor, 'b');
            k = 8;
        }
        if (k == 8 || k == 127) {
            if (k == 8 ? !s.cursorend : s.cursor >= s.MaxCursor()) { return; }
            cell->AddUndo(&doc, true);
            if (k == 8) {
                cell->text.Backspace(s);
            } else {
                cell->text.Delete(s);
            }
            insertstart = min(insertstart, s.cursor);
        } else if (k >= ' ') {
            if (mode == Replace && s.cursorend < s.MaxCursor()) { s.cursorend++; }
            bool skip = false;
            doc.Key(k, k, false, false, false, skip);
        }
    }

    void Repeat(int n, auto &position, auto step) {
        while (n-- > 0 && !failed) {
            auto before = position;
            step();
            if (position == before) { break; }
        }
    }

    static int Word(const wxString &t, int pos, int key) {
        int len = t.size();
        auto kind = [&](int i) {
            return key < 'a' ? (wxIsspace(t[i]) ? TEXT_SPACE : TEXT_CHAR)
                             : Selection::CharType(t[i]);
        };
        if (key == 'b' || key == 'B') {
            if (!pos) { return pos; }
            pos--;
            while (pos && kind(pos) == TEXT_SPACE) { pos--; }
            while (pos && kind(pos - 1) == kind(pos)) { pos--; }
        } else if (key == 'e' || key == 'E') {
            if (pos + 1 >= len) { return pos; }
            pos++;
            while (pos + 1 < len && kind(pos) == TEXT_SPACE) { pos++; }
            while (pos + 1 < len && kind(pos + 1) == kind(pos)) { pos++; }
        } else if (pos < len) {
            auto type = kind(pos);
            while (pos < len && kind(pos) == type) { pos++; }
            while (pos < len && kind(pos) == TEXT_SPACE) { pos++; }
        }
        return pos;
    }

    void Store() {
        if (reg == '_') { return; }
        if (reg == '.' || reg == '%' || reg == '/' || reg == ':') {
            return Error(_("Read-only register."));
        }
        shared_ptr<Cell> value;
        if (s.TextEdit()) {
            value = make_shared<Cell>();
            auto &text = value->text;
            text = s.GetCell()->text;
            text.cell = value.get();
            text.image = nullptr;
            text.RemoveText(s.cursorend, s.MaxCursor() - s.cursorend);
            text.RemoveText(0, s.cursor);
        } else {
            value = s.grid->CloneSel(s);
        }
        auto &regs = sys->registers;
        int name = reg;
        if (name >= 'A' && name <= 'Z') {
            name += 'a' - 'A';
            if (sys->macros.contains(name)) { return Error(_("Register types differ.")); }
            if (auto it = regs.find(name); it != regs.end()) {
                auto &prev = *it->second.value;
                if (bool(prev.grid) != bool(value->grid) ||
                    (prev.grid && it->second.shape != mode)) {
                    return Error(_("Register types differ."));
                }
                auto combined = prev.Clone(nullptr);
                if (prev.grid) {
                    auto &a = *combined->grid, &b = *value->grid;
                    bool cols = mode == Columns;
                    int dx = cols ? a.xs : 0, dy = cols ? 0 : a.ys;
                    if ((cols ? a.ys != b.ys : a.xs != b.xs)) {
                        return Error(_("Selection size mismatch."));
                    }
                    if (int64_t(dx + b.xs) * (dy + b.ys) > g_max_grid_cells) {
                        return Error(_("Grid too large."));
                    }
                    if (cols) {
                        a.InsertCells(dx, -1, b.xs, 0);
                        copy(b.colwidths.begin(), b.colwidths.end(), a.colwidths.begin() + dx);
                    } else {
                        a.InsertCells(-1, dy, 0, b.ys);
                    }
                    loop(j, b.ys) loop(i, b.xs) {
                        b.C(i, j)->parent = combined.get();
                        a.C(dx + i, dy + j) = std::move(b.C(i, j));
                    }
                } else {
                    auto pos = combined->text.t.size();
                    combined->text.InsertText(pos, value->text.t);
                    combined->text.OverlayRuns(pos, value->text);
                }
                value = std::move(combined);
            }
        }
        if (name == '+' || name == '*') {
            wxTheClipboard->UsePrimarySelection(name == '*');
            doc.Copy(wxID_COPY);
            wxTheClipboard->UsePrimarySelection(false);
        }
        if (name == '"') {
            name = op == 'y' ? '0' : s.TextEdit() ? '-' : '1';
            if (name == '1') {
                for (int i = '9'; i > '1'; --i) {
                    if (regs.contains(i - 1)) {
                        regs[i] = regs.at(i - 1);
                    } else {
                        regs.erase(i);
                    }
                }
            }
        }
        if (name == recording) { return Error(_("Register types differ.")); }
        auto &last = regs['"'];
        last = {std::move(value), mode};
        if (name != '+' && name != '*') {
            sys->macros.erase(name);
            regs[name] = last;
        }
        sys->frame->UpdateRegisters(name == '+' || name == '*');
    }

    void Put(bool after, int n) {
        if (reg >= 'A' && reg <= 'Z') { reg += 'a' - 'A'; }
        if (reg == '+' || reg == '*') {
            if (s.TextEdit() && !Selecting() && after) {
                s.cursor = s.cursorend = min(s.cursor + 1, s.MaxCursor());
            }
            wxTheClipboard->UsePrimarySelection(reg == '*');
            message = doc.Action(wxID_PASTE);
            wxTheClipboard->UsePrimarySelection(false);
            mode = Normal;
            if (s.TextEdit()) { Cursor(s.cursor - 1); }
            return;
        }
        auto it = sys->registers.find(reg);
        if (it != sys->registers.end() && it->second.value->grid && !s.TextEdit()) {
            return PutGrid(*it->second.value->grid, it->second.shape, after, n);
        }
        auto value = RegisterText(reg);
        if (value.empty()) { return Error(_("Empty register.")); }
        Text::FilterControls(value);
        const Text *style = it != sys->registers.end() && !it->second.value->grid
                                ? &it->second.value->text
                                : nullptr;
        if (Selecting() && !s.TextEdit()) {
            s.grid->cell->AddUndo(&doc, s, false);
            doc.CollectCellsSel(false);
            for (auto *c : doc.itercells) {
                c->text.SetText(value);
                if (style) { c->text.OverlayRuns(0, *style); }
                c->text.WasEdited();
                doc.EndFormulaEdit(c, false);
                c->Reset();
            }
            mode = Normal;
            Select(s.x, s.y);
        } else {
            if (!s.GetCell()) { return Error(doc.OneCell()); }
            bool text = s.TextEdit();
            if (!text) {
                s.EnterEdit(&doc);
                doc.OnIdle();
            }
            if (!Selecting() && after) {
                s.cursor = s.cursorend = text ? min(s.cursor + 1, s.MaxCursor()) : s.MaxCursor();
            }
            mode = Normal;
            s.GetCell()->AddUndo(&doc, true);
            loop(i, n) s.GetCell()->text.Insert(&doc, value, s, true, style);
            Cursor(s.cursor - 1);
            if (!text) { Finish(); }
        }
    }

    void PutGrid(Grid &block, Mode shape, bool after, int n) {
        Finish();
        bool columns = shape == Columns;
        auto g = s.grid;
        int row = s.y, col = s.x, width = s.xs, height = s.ys;
        int addx = 0, addy = 0;
        bool empty = !Selecting() && s.GetCell() && !s.GetCell()->HasContent() &&
                     !s.GetCell()->formula && s.GetCell()->note.empty() &&
                     (shape == Normal || shape == Visual || (shape == Rows && g->ys == 1) ||
                      (columns && g->xs == 1 && g->ys == 1));
        if (Selecting()) {
            if (width % block.xs || height % block.ys) {
                return Error(_("Selection size mismatch."));
            }
        } else {
            if (n > g_max_grid_cells / block.xs / block.ys) { return Error(_("Grid too large.")); }
            width = block.xs * (columns ? n : 1);
            height = block.ys * (columns ? 1 : n);
            if (shape == Rows) { col = 0; }
            if (empty) {
                addx = max(0, col + width - g->xs);
                addy = height - 1;
                for (int i = col; i < min(g->xs, col + width); i++) {
                    auto &c = g->C(i, row);
                    if (c->HasContent() || c->formula || !c->note.empty()) {
                        empty = false;
                        break;
                    }
                }
            }
            if (!empty && columns) {
                col += after;
                row = 0;
                addx = width;
                addy = max(0, height - g->ys);
            } else if (!empty) {
                row += after;
                if (shape == Rows || width == g->xs) { col = 0; }
                addx = max(0, col + width - g->xs);
                addy = height;
            }
            if (int64_t(g->xs + addx) * (g->ys + addy) > g_max_grid_cells) {
                return Error(_("Grid too large."));
            }
        }
        g->cell->AddUndo(&doc, Selecting() ? s : Selection(), false);
        if (addx) { g->InsertCells(columns && !empty ? col : g->xs, -1, addx, 0); }
        if (addy) { g->InsertCells(-1, empty ? row + 1 : columns ? g->ys : row, 0, addy); }
        loop(i, width) {
            if (columns && addx) { g->colwidths[col + i] = block.colwidths[i % block.xs]; }
            loop(j, height) {
                g->C(col + i, row + j) = block.C(i % block.xs, j % block.ys)->Clone(g->cell);
            }
        }
        mode = Normal;
        Select(shape == Rows ? s.x : col, columns ? s.y : row);
    }

    void Group(bool deeper, int levels) {
        if (s.TextEdit() || doc.MultiSel()) { return Error(_("Select a cell or a block.")); }
        if (deeper) {
            if (auto error = s.Wrap(&doc, levels, false); !error.empty()) { return Error(error); }
        } else {
            auto &g = *s.grid;
            vector<int> widths(s.xs), heights(s.ys);
            vector<shared_ptr<Grid>> blocks;
            loop(j, s.ys) loop(i, s.xs) {
                auto *c = g.C(s.x + i, s.y + j).get();
                if (!c->grid) { return Error(doc.NoGrid()); }
                auto &block = blocks.emplace_back();
                loop(k, levels) {
                    if (!c->grid || c->HasHeader() || c->formula || !c->note.empty()) { break; }
                    block = c->grid;
                    if (block->cells.size() != 1) { break; }
                    c = block->C(0, 0).get();
                }
                if (!block) { return Error(_("The parent has content.")); }
                widths[i] = max(widths[i], block->xs);
                heights[j] = max(heights[j], block->ys);
            }
            int64_t w = accumulate(widths.begin(), widths.end(), int64_t(0));
            int64_t h = accumulate(heights.begin(), heights.end(), int64_t(0));
            if (w > g_max_grid_cells / h) { return Error(_("Grid too large.")); }
            int right = s.x + w, bottom = s.y + h;
            int dx = max(0, right - g.xs), dy = max(0, bottom - g.ys);
            for (int j = s.y; j < bottom - dy; ++j) {
                for (int i = s.x; i < right - dx; ++i) {
                    if (i < s.x + s.xs && j < s.y + s.ys) { continue; }
                    auto &c = g.C(i, j);
                    if (!c->HasContent() && !c->formula && c->note.empty()) { continue; }
                    if (j < s.y + s.ys) {
                        dx = max(dx, right - i);
                    } else {
                        dy = max(dy, bottom - j);
                    }
                }
            }
            if (int64_t(g.xs + dx) * (g.ys + dy) > g_max_grid_cells) {
                return Error(_("Grid too large."));
            }
            g.cell->AddUndo(&doc, s, true);
            if (dx) { g.InsertCells(s.x + s.xs, -1, dx, 0); }
            if (dy) { g.InsertCells(-1, s.y + s.ys, 0, dy); }
            for (int j = s.ys - 1; j >= 0; --j) {
                bottom -= heights[j];
                int left = right;
                for (int i = s.xs - 1; i >= 0; --i) {
                    left -= widths[i];
                    auto &slot = g.C(left, bottom);
                    swap(slot, g.C(s.x + i, s.y + j));
                    auto &block = blocks[i + j * s.xs];
                    slot->grid = block;
                    block->cell = slot.get();
                    block->ResetChildren();
                    Selection dest(s.grid, left, bottom, 1, 1);
                    block->MergeWithParent(s.grid, dest, &doc);
                }
            }
        }
        mode = Normal;
        Select(s.x, s.y);
    }

    void Operate() {
        if (Grouping()) { return Group(op == '>', 1); }
        if (op == 1 || op == 24) {
            auto amount = (op == 1 ? 1 : -1) * max(1, count);
            int index = 0;
            doc.CollectCellsSel(false);
            for (auto *c : doc.itercells) {
                if (c->formula) { continue; }
                auto &t = c->text;
                int end = s.TextEdit() && Selecting() ? s.cursorend : t.t.size();
                int a = s.TextEdit() ? s.cursor : 0;
                auto digit = [&](int i) { return t.t[i] >= '0' && t.t[i] <= '9'; };
                while (a < end && !digit(a)) { ++a; }
                if (a == end) { continue; }
                while (a && digit(a - 1)) { --a; }
                int b = a;
                while (b < end && digit(b)) { ++b; }
                if (a && t.t[a - 1] == '-' && (a == 1 || !digit(a - 2))) { --a; }
                long long value;
                long long delta = static_cast<long long>(amount) * (prefix == 'g' ? index + 1 : 1);
                if (!t.t.Mid(a, b - a).ToLongLong(&value) ||
                    (delta > 0 ? value > LLONG_MAX - delta : value < LLONG_MIN - delta)) {
                    continue;
                }
                auto replacement = wxString::Format("%lld", value + delta);
                if (t.t[a] == '0' && value + delta >= 0 && replacement.size() < b - a) {
                    replacement.Pad(b - a - replacement.size(), '0', false);
                }
                if (!index++) {
                    if (s.TextEdit()) {
                        c->AddUndo(&doc, true);
                    } else {
                        s.grid->cell->AddUndo(&doc, s, false);
                    }
                }
                t.ReplaceText(a, b - a, replacement);
                t.WasEdited();
                c->ResetLayout();
                if (s.TextEdit()) { s.cursor = a + replacement.size() - 1; }
            }
            mode = Normal;
            if (s.TextEdit()) {
                Cursor(s.cursor);
            } else {
                Select(s.x, s.y);
            }
            return;
        }
        if (op == 'u' || op == 'U' || op == '~') {
            bool first = true;
            doc.CollectCellsSel(false);
            for (auto *c : doc.itercells) {
                if (c->formula) { continue; }
                auto &t = c->text;
                int a = s.TextEdit() ? s.cursor : 0;
                int b = s.TextEdit() ? s.cursorend : t.t.size();
                for (int i = a; i < b; ++i) {
                    wxUniChar ch = t.t[i];
                    bool upper = op == 'U' || (op == '~' && wxIslower(ch));
                    wxUniChar next = upper ? wxToupper(ch) : wxTolower(ch);
                    if (ch == next) { continue; }
                    if (first) {
                        s.grid->cell->AddUndo(&doc, s, false);
                        first = false;
                    }
                    t.ReplaceText(i, 1, wxString(next));
                    t.WasEdited();
                    c->Reset();
                }
            }
            mode = Normal;
            if (s.TextEdit()) {
                Cursor(op == '~' ? s.cursorend : s.cursor);
            } else {
                Select(s.x, s.y);
            }
            return;
        }
        if (s.TextEdit()) {
            if (s.cursor < s.cursorend) {
                Store();
                if (failed) {
                    if (!Selecting()) { Cursor(x); }
                    return;
                }
                if (op != 'y') {
                    s.GetCell()->AddUndo(&doc, true);
                    s.GetCell()->text.RangeSelRemove(s);
                }
            }
            mode = op == 'c' ? Insert : Normal;
            if (mode == Insert) {
                returntext = !direct;
            } else {
                Cursor(s.cursor);
            }
            return;
        }
        Store();
        if (failed) { return; }
        auto g = s.grid;
        auto col = mode == Rows ? x : s.x;
        auto row = mode == Columns ? y : s.y;
        if (op != 'y') {
            g->cell->AddUndo(&doc, s, false);
            if (op == 'd' && mode == Rows && s.ys < g->ys) {
                g->DeleteCells(-1, s.y, 0, -s.ys);
            } else if (op == 'd' && mode == Columns && s.xs < g->xs) {
                g->DeleteCells(s.x, -1, -s.xs, 0);
            } else {
                doc.CollectCellsSel(false);
                for (auto *c : doc.itercells) {
                    if (op == 'c') {
                        c->text.SetText("");
                        doc.EndFormulaEdit(c, false);
                        c->Reset();
                    } else {
                        c->Clear();
                        c->note.clear();
                    }
                    c->text.WasEdited();
                }
                if (op == 'd' && mode == Rows && g->ys > 1) { g->DeleteCells(-1, 1, 0, 1 - g->ys); }
                if (op == 'd' && mode == Columns && g->xs > 1) {
                    g->DeleteCells(1, -1, 1 - g->xs, 0);
                }
            }
        }
        mode = Normal;
        Select(col, row);
        if (op == 'c') {
            s.EnterEdit(&doc);
            mode = Insert;
            returntext = false;
        }
    }

    void Object(int k, bool around, int n) {
        auto &t = s.GetCell()->text.t;
        int len = t.size(), from = x, to = x;
        if (k == 'w' || k == 'W') {
            if (!len) {
                if (op == 'c') { return Operate(); }
                return Error(_("No text selected."));
            }
            auto kind = [&](int i) {
                return k == 'w'          ? Selection::CharType(t[i])
                       : wxIsspace(t[i]) ? TEXT_SPACE
                                         : TEXT_CHAR;
            };
            while (from && kind(from - 1) == kind(x)) { from--; }
            if (kind(x) == TEXT_SPACE) {
                while (to < len && kind(to) == TEXT_SPACE) { to++; }
            } else {
                to = from;
                Repeat(n - 1, to, [&] { to = Word(t, to, k); });
                if (to < len) {
                    auto type = kind(to);
                    while (to < len && kind(to) == type) { to++; }
                }
            }
            if (around) {
                if (to == len) {
                    while (from && wxIsspace(t[from - 1])) { from--; }
                } else if (kind(x) == TEXT_SPACE) {
                    auto type = kind(to);
                    while (to < len && kind(to) == type) { to++; }
                } else {
                    while (to < len && wxIsspace(t[to])) { to++; }
                }
            }
        } else {
            wxString pairs = "()[]{}<>\"\"''``";
            int i = pairs.Find(wxUniChar(k));
            if (i < 0 || !len) { return Error(_("No matching pair.")); }
            auto left = pairs[i & ~1], right = pairs[i | 1];
            if (left == right) {
                from = -1;
                for (to = 0; to < len; to++) {
                    if (t[to] != left || (to && t[to - 1] == '\\')) { continue; }
                    if (from < 0) {
                        from = to;
                    } else if (to >= x) {
                        break;
                    } else {
                        from = -1;
                    }
                }
            } else {
                if (x < len && t[x] == right) { from--; }
                int depth = 0;
                for (; from >= 0; from--) {
                    if (t[from] == right) { depth++; }
                    if (t[from] == left && depth-- == 0) { break; }
                }
                if (from < 0) {
                    from = t.find(left, x);
                    if (from < 0) { return Error(_("No matching pair.")); }
                }
                depth = 0;
                for (to = from + 1; to < len; to++) {
                    if (t[to] == left) { depth++; }
                    if (t[to] == right && depth-- == 0) { break; }
                }
            }
            if (from < 0 || to == len) { return Error(_("No matching pair.")); }
            from += !around;
            to += around;
        }
        s.cursor = ax = from;
        s.cursorend = to;
        x = max(from, to - 1);
        if (op) { Operate(); }
    }

    void TextStep(Selection &at, int k, bool wrap, bool &inclusive) {
        auto &t = at.GetCell()->text.t;
        int len = t.size(), &pos = at.cursor;
        bool left = !pos && (k == 'h' || k == 'b' || k == 'B');
        switch (k) {
            case 'h': pos = max(0, pos - 1); break;
            case 'l': pos = min(len, pos + 1); break;
            case '0': pos = 0; break;
            case '^':
                pos = 0;
                while (pos < len && wxIsspace(t[pos])) { pos++; }
                break;
            case '$': pos = len; break;
            case 'e':
            case 'E': inclusive = true; [[fallthrough]];
            case 'b':
            case 'B':
            case 'w':
            case 'W': pos = Word(t, pos, k); break;
            case '%': {
                wxString pairs = "()[]{}";
                int i = -1;
                while (pos < len && (i = pairs.Find(t[pos])) < 0) { pos++; }
                if (i < 0) { return Error(_("No matching pair.")); }
                int step = i % 2 ? -1 : 1, depth = 1;
                while (depth) {
                    pos += step;
                    if (pos < 0 || pos >= len) { return Error(_("No matching pair.")); }
                    depth += (t[pos] == pairs[i]) - (t[pos] == pairs[i ^ 1]);
                }
                inclusive = true;
                break;
            }
            default: return Error(_("Unknown command."));
        }
        bool right = pos == len && (k == 'l' || k == 'w' || k == 'W');
        if (op || Selecting() || playing || replaying || !(left || right)) { return; }
        auto before = at;
        GridStep(at, k == 'W' ? 'w' : k == 'B' ? 'b' : k, wrap);
        if (at.EqLoc(before)) { return; }
        at.textedit = at.GetCell()->HasText() || at.GetCell()->formula;
        at.cursor = left ? max(0, at.MaxCursor() - 1) : 0;
    }

    void Branch(int key, int n) {
        if (!s.GetCell()) { return Error(doc.OneCell()); }
        Finish();
        mode = Normal;
        auto start = s;
        auto origin = Here();
        Repeat(n, s, [&] {
            if (Typing()) { return; }
            auto *c = s.GetCell();
            if (key == 'E') {
                auto *parent = c->parent;
                if (!parent->parent) { return; }
                s.grid->lastchild = {s.x, s.y};
                doc.SetSelect(parent->parent->grid->FindCell(parent));
            } else {
                if (!c->grid) {
                    if (key != Child) { return; }
                    if (c->Depth() >= g_max_depth) { return Error(_("Grid too large.")); }
                    doc.Action(A_ENTERGRID);
                    s.EnterEdit(&doc);
                    mode = Insert;
                    returntext = false;
                    return;
                }
                if (key == Child && replaying) { return Error(_("Nothing to repeat.")); }
                auto p = c->grid->lastchild;
                doc.SetSelect(
                    {c->grid, min(p.x, c->grid->xs - 1), min(p.y, c->grid->ys - 1), 1, 1});
            }
        });
        if (!s.EqLoc(start)) {
            Remember(std::move(origin));
            doc.ScrollOrZoom(true);
        }
    }

    Selection Walk(Selection next, bool reverse, bool local, bool wrap) {
        auto start = next;
        auto expanded = [local](const Cell *c) {
            return !local && c && c->grid && !c->grid->folded && !c->tiny;
        };
        do {
            if (!reverse && expanded(next.GetCell())) {
                next = {next.GetCell()->grid, 0, 0, 1, 1};
            } else {
                bool ascend = false;
                for (;;) {
                    auto &g = *next.grid;
                    int i = next.x + next.y * g.xs + (reverse ? -1 : 1);
                    if (i >= 0 && i < g.xs * g.ys) {
                        next.x = i % g.xs;
                        next.y = i / g.xs;
                        break;
                    }
                    if (local || g.cell == doc.currentdrawroot || !g.cell->parent) {
                        if (!wrap) { return {}; }
                        wrap = false;
                        next = {next.grid, reverse ? g.xs - 1 : 0, reverse ? g.ys - 1 : 0, 1, 1};
                        break;
                    }
                    next = g.cell->parent->grid->FindCell(g.cell);
                    if (reverse) {
                        ascend = true;
                        break;
                    }
                }
                while (reverse && !ascend && expanded(next.GetCell())) {
                    auto child = next.GetCell()->grid;
                    next = {child, child->xs - 1, child->ys - 1, 1, 1};
                }
            }
            auto *c = next.GetCell();
            if (c && !c->TinyOrFiltered() && (c->HasContent() || !c->note.empty() || c->formula)) {
                return next;
            }
        } while (!next.EqLoc(start));
        return {};
    }

    void MoveRows(int delta) {
        Finish();
        auto &g = *s.grid;
        delta = clamp(delta, -s.y, g.ys - s.y - s.ys);
        if (!delta) { return; }
        g.cell->AddUndo(&doc, Selection(), false);
        auto first = g.cells.begin() + g.xs * s.y;
        auto last = first + g.xs * s.ys;
        if (delta > 0) {
            rotate(first, last, last + delta * g.xs);
        } else {
            rotate(first + delta * g.xs, first, last);
        }
        s.y += delta;
        ay += delta;
        y += delta;
        doc.begindrag = s;
    }

    void Indent(bool deeper, int n) {
        Finish();
        auto from = s.grid;
        auto *parent = from->cell;
        int rows = Selecting() ? s.ys : min(n, from->ys - s.y);
        if (deeper && s.y == 0) { return; }
        if (!deeper && !parent->parent) {
            return Error(_("Cannot move this cell up in the hierarchy."));
        }
        int col = mode == Rows ? x : s.x;
        auto *target = deeper ? from->C(col, s.y - 1).get() : parent->parent;
        auto dest = target->grid;
        int width = max(from->xs, dest ? dest->xs : 0);
        int height = dest ? dest->ys : 0;
        if (int64_t(width) * (height + rows) > g_max_grid_cells) {
            return Error(_("Grid too large."));
        }
        if (deeper) {
            int depth = 0, leaves = 0;
            loop(j, rows) loop(i, from->xs) from->C(i, s.y + j)->MaxDepthLeaves(0, depth, leaves);
            if (depth + target->Depth() >= g_max_depth) { return Error(_("Grid too large.")); }
        }
        if (!deeper && parent == doc.currentdrawroot) { doc.Zoom(-1); }
        auto *scope = deeper ? parent : target;
        scope->AddUndo(&doc);
        auto at = deeper ? height : dest->FindCell(parent).y + 1;
        if (!dest) {
            target->AddGrid(width, rows);
            dest = target->grid;
            dest->colwidths = from->colwidths;
        } else {
            if (width > dest->xs) { dest->InsertCells(dest->xs, -1, width - dest->xs, 0); }
            dest->InsertCells(-1, at, 0, rows);
        }
        loop(j, rows) loop(i, from->xs) {
            auto &c = dest->C(i, at + j);
            c = std::move(from->C(i, s.y + j));
            c->parent = target;
        }
        if (rows == from->ys) {
            parent->grid.reset();
        } else {
            from->DeleteCells(-1, s.y, 0, -rows);
        }
        dest->folded = false;
        scope->ResetChildren();
        mode = Normal;
        doc.SetSelect({dest, col, at, 1, 1});
        doc.ScrollOrZoom(true);
    }

    Selection Neighbor(Selection at, int key, bool wrap) {
        bool tab = key == 't' || key == 'T';
        bool local = !tab && key >= 'A' && key <= 'Z';
        if (local) { key += 'a' - 'A'; }
        bool vertical = key == 'j' || key == 'k';
        int step = key == 'h' || key == 'k' || key == 'T' ? -1 : 1;
        auto *from = at.GetCell();
        auto expanded = [&](Cell *c) {
            return !local && !tab && c->grid && !c->grid->folded && !c->tiny;
        };
        bool enter = expanded(from) && step > 0 && from->verticaltextandgrid == vertical;
        if (!enter) {
            for (;;) {
                auto &g = *at.grid;
                int size = tab ? g.xs * g.ys : vertical ? g.ys : g.xs;
                int i = tab ? at.y * g.xs + at.x : vertical ? at.y : at.x;
                bool found = false;
                loop(j, size) {
                    i += step;
                    if (i < 0 || i >= size) {
                        if (!wrap || (g.cell->parent && !local)) { break; }
                        i = (i + size) % size;
                    }
                    int col = tab ? i % g.xs : vertical ? at.x : i;
                    int row = tab ? i / g.xs : vertical ? i : at.y;
                    auto &c = g.C(col, row);
                    if (c->text.filtered && !c->grid) { continue; }
                    at.x = col;
                    at.y = row;
                    found = true;
                    break;
                }
                if (found) { break; }
                if (local || !g.cell->parent) { return {}; }
                g.lastchild = {at.x, at.y};
                at = g.cell->parent->grid->FindCell(g.cell);
                if (step < 0 && (tab || g.cell->verticaltextandgrid == vertical)) { return at; }
            }
        }
        while (expanded(at.GetCell())) {
            auto *c = at.GetCell();
            auto &g = *c->grid;
            if (!enter && c->verticaltextandgrid == vertical && step > 0) { break; }
            int pos = vertical
                          ? from->GetX(&doc) + g_margin_extra - c->GetX(&doc)
                          : from->GetY(&doc) + from->ycenteroff + from->tys / 2 - c->GetY(&doc);
            auto &offsets = vertical ? g.coloffsets : g.rowoffsets;
            int line = 0;
            if (g.HasCachedGeometry()) {
                if (!enter && c->verticaltextandgrid != vertical && pos < offsets.front()) {
                    break;
                }
                line = max(
                    0, int(upper_bound(offsets.begin(), offsets.end(), pos) - offsets.begin()) - 1);
            } else if (!enter && c->verticaltextandgrid != vertical) {
                break;
            }
            int edge = step > 0 ? 0 : (vertical ? g.ys : g.xs) - 1;
            Selection child(c->grid, vertical ? line : edge, vertical ? edge : line, 1, 1);
            while (child.GetCell()->text.filtered && !child.GetCell()->grid) {
                edge += step;
                if (edge < 0 || edge >= (vertical ? g.ys : g.xs)) {
                    return enter ? Neighbor(at, key - 'a' + 'A', wrap) : at;
                }
                (vertical ? child.y : child.x) = edge;
            }
            at = child;
            if (enter) { break; }
        }
        return at;
    }

    void MoveCell(int key, int n) {
        auto dest = s;
        bool crossed = false, saved = false;
        Repeat(n, dest, [&] {
            auto next = Neighbor(dest, key, false);
            if (!next.grid || next.EqLoc(dest)) {
                if (playing || replaying) { failed = true; }
                return;
            }
            auto &a = dest.grid->C(dest.x, dest.y);
            auto &b = next.grid->C(next.x, next.y);
            if (dest.grid != next.grid) {
                crossed = true;
                bool related = a->IsParentOf(b.get()) || b->IsParentOf(a.get());
                if (!related && a->Depth() != b->Depth()) {
                    auto *higher = a->Depth() < b->Depth() ? a.get() : b.get();
                    int depth = 0, leaves = 0;
                    higher->MaxDepthLeaves(0, depth, leaves);
                    if (depth + max(a->Depth(), b->Depth()) > g_max_depth) {
                        return Error(_("Grid too large."));
                    }
                }
                Selection scope;
                scope.Merge(dest, next);
                int zoom = scope.grid->cell->Depth() - int(doc.drawpath.size());
                if (zoom < 0) {
                    doc.Zoom(zoom);
                    doc.SetSelect(dest);
                }
                scope.grid->cell->AddUndo(&doc, scope, true);
                saved = false;
                if (related) { swap(a->grid, b->grid); }
                swap(a, b);
                if (related) {
                    if (a->grid) { a->grid->ReParent(a.get()); }
                    if (b->grid) { b->grid->ReParent(b.get()); }
                }
                a->parent = dest.grid->cell;
                b->parent = next.grid->cell;
                a->ResetChildren();
                b->ResetChildren();
                a->ResetLayout();
                b->ResetLayout();
            } else {
                if (!saved) {
                    dest.grid->cell->AddUndo(&doc, Selection(), false);
                    saved = true;
                }
                swap(a, b);
                if (dest.x != next.x) {
                    a->Reset();
                    b->Reset();
                }
            }
            doc.SetSelect(next);
            if (n > 1 && key >= 'a') {
                next.grid->cell->ResetLayout();
                doc.UpdateLayout();
            }
            dest = next;
        });
        if (saved) { dest.grid->cell->ResetLayout(); }
        if (crossed) { doc.ScrollOrZoom(true); }
    }

    void GridStep(Selection &at, int k, bool wrap) {
        auto &g = *at.grid;
        bool local = op || Selecting();
        Selection next;
        switch (k) {
            case '0': at.x = 0; return;
            case '^':
                at.x = 0;
                while (at.x + 1 < g.xs && !at.GetCell()->HasContent()) { at.x++; }
                return;
            case '$': at.x = g.xs - 1; return;
            case 'W':
            case 'B':
            case 'w':
            case 'b':
            case 'e':
                next = Walk(at, k == 'b' || k == 'B', local || k == 'W' || k == 'B', wrap);
                break;
            case 't':
            case 'T':
                if (local) {
                    int i = clamp(at.y * g.xs + at.x + (k == 'T' ? -1 : 1), 0, g.xs * g.ys - 1);
                    at.x = i % g.xs;
                    at.y = i / g.xs;
                    return;
                }
                [[fallthrough]];
            case 'H':
            case 'J':
            case 'K':
            case 'L':
            case 'h':
            case 'j':
            case 'k':
            case 'l':
                if (local) {
                    int dx = (k == 'l') - (k == 'h'), dy = (k == 'j') - (k == 'k');
                    at.x = clamp(at.x + dx, 0, op && !Grouping() ? g.xs : g.xs - 1);
                    at.y = clamp(at.y + dy, 0, g.ys - 1);
                    return;
                }
                next = Neighbor(at, k, wrap);
                break;
            default: return Error(_("Unknown command."));
        }
        if (next.grid && !next.EqLoc(at)) {
            at = next;
        } else if (playing || replaying) {
            failed = true;
        }
    }

    void FindStep(Selection &at, int step) {
        int &pos = at.TextEdit() ? at.cursor : at.x;
        int limit = at.TextEdit() ? at.MaxCursor() : at.grid->xs;
        for (pos += step; pos >= 0 && pos < limit; pos += step) {
            auto &label = at.GetCell()->text.t;
            if (!label.empty() && label[at.TextEdit() ? pos : 0] == target) { return; }
        }
        Error(_("No matches for search."));
    }

    void Motion(int k, int n) {
        bool text = s.TextEdit();
        bool wrap = !op && !Selecting() && !count && !playing && !replaying;
        if (!text && (op || Selecting())) {
            if (k == 'H' || k == 'J' || k == 'K' || k == 'L' || k == 'W' || k == 'B') {
                k += 'a' - 'A';
            }
            if (op && (k == 't' || k == 'T')) { k = k == 't' ? 'l' : 'h'; }
        }
        Selection dest = text ? s : Selection(s.grid, x, y, 1, 1);
        if (text) { dest.cursor = x; }
        bool inclusive = false, crossed = false;
        auto &g = *s.grid;
        if (!text && (k == 'g' || k == 'G')) {
            dest.y = k == 'G' && !count && !multiplier ? g.ys - 1 : n - 1;
        } else if (k == ';' || k == ',') {
            int step = (findkey == 'f' || findkey == 't') != (k == ',') ? 1 : -1;
            bool till = findkey == 't' || findkey == 'T';
            int &pos = text ? dest.cursor : dest.x;
            if (till && !prefix) { pos += step; }
            Repeat(n, dest, [&] { FindStep(dest, step); });
            if (till) { pos -= step; }
            inclusive = step > 0;
        } else {
            Repeat(n, dest, [&] {
                if (dest.TextEdit()) {
                    TextStep(dest, k, wrap, inclusive);
                } else {
                    GridStep(dest, k, wrap);
                }
                crossed |= dest.grid != s.grid;
            });
        }
        if (failed) { return; }
        if (!op && !Selecting() && !dest.EqLoc(s)) {
            if (crossed || k == 'w' || k == 'b' || k == 'W' || k == 'B') { Remember(Here()); }
            Finish();
            doc.SetSelect({dest.grid, dest.x, dest.y, 1, 1});
            x = dest.x;
            y = dest.y;
            if (crossed) { doc.ScrollOrZoom(true); }
            if (dest.TextEdit()) {
                s.EnterEdit(&doc);
                doc.OnIdle();
                Cursor(dest.cursor);
            }
            return;
        }
        if (text) {
            int to = dest.cursor;
            if (!op) { return Cursor(to); }
            auto &t = s.GetCell()->text.t;
            if (op == 'c' && (k == 'w' || k == 'W') && !t.empty() && !wxIsspace(t[x])) {
                while (to > x && wxIsspace(t[to - 1])) { to--; }
            }
            s.cursor = min(x, to);
            s.cursorend = min(max(x, to) + inclusive, s.MaxCursor());
            return Operate();
        }
        int cx = dest.x, cy = dest.y;
        if (Grouping()) {
            if (cx == x && cy == y && (k == 'j' || k == 'k' || k == 'h' || k == 'l')) { return; }
            ax = x;
            ay = y;
            mode = Visual;
        } else if (op) {
            if ((k == 'k' || k == 'j') && cy == y) { return; }
            if (k == 'b' && cx == x && cy == y) { return; }
            ax = x;
            ay = y;
            mode = k == 'j' || k == 'k' || k == 'g' || k == 'G' ? Rows : Visual;
            if ((k == 'w' || k == 'b' || k == 'e') && cy != y) {
                cy = y;
                cx = k == 'b' ? 0 : g.xs;
            }
            if (k == 'l' || (k == 'w' && cx > x)) { cx--; }
            if (k == 'h' || k == 'b' || k == '0' || (k == '^' && cx < x)) {
                if (!x) {
                    mode = Normal;
                    return;
                }
                ax--;
            }
        }
        Select(cx, cy);
        if (op) { Operate(); }
    }

    void Search(const wxString &term, bool backwards, int n = 1) {
        auto origin = Here();
        if (!term.empty()) {
            sys->searchstring = sys->casesensitivesearch ? term : term.Lower();
            sys->frame->filter->ChangeValue(term);
            sys->frame->UpdateRegisters();
        }
        sys->darkennonmatchingcells = !sys->searchstring.empty();
        Finish();
        mode = Normal;
        Repeat(n, s, [&] {
            auto error = doc.SearchNext(false, true, backwards);
            if (!error.empty()) { Error(error); }
        });
        if (Here() != origin) { Remember(std::move(origin)); }
    }

    static inline const map<int, wxString> actions = {{A_NEXTFILE, "bn"},
                                                      {A_PREVFILE, "bp"},
                                                      {A_SAVEALL, "wa"},
                                                      {A_EDITNOTE, "note"},
                                                      {A_HYPERLINK, "link"},
                                                      {A_TRANSPOSE, "transpose"},
                                                      {A_FLATTEN, "flatten"},
                                                      {A_HIFY, "tree"},
                                                      {A_SPLITCELL, "split"},
                                                      {A_FILTERS, "filter"},
                                                      {A_FILTEROFF, "nofilter"},
                                                      {wxID_BOLD, "bold"},
                                                      {wxID_ITALIC, "italic"},
                                                      {wxID_EXECUTE, "run"},
                                                      {A_TAGADD, "tag"},
                                                      {A_TAGREMOVE, "untag"},
                                                      {wxID_UNDERLINE, "underline"},
                                                      {wxID_STRIKETHROUGH, "strike"},
                                                      {A_ALIGNLEFT, "left"},
                                                      {A_ALIGNRIGHT, "right"},
                                                      {A_ALIGNCENTER, "center"},
                                                      {A_IMAGE, "image"},
                                                      {A_COLLAPSE, "collapse"},
                                                      {A_UNFOLDALL, "unfold"},
                                                      {A_FOLDALL, "fold"},
                                                      {A_MARKFORMULA, "formula"},
                                                      {wxID_PRINT, "print"}};

    void Ex(wxString line) {
        line.Trim().Trim(false);
        auto cmd = line.BeforeFirst(' ');
        auto path = line.AfterFirst(' ').Trim(false);
        static const map<wxString, int> pickers = {
            {"help", A_KEYS},      {"h", A_KEYS},        {"actions", A_ACTIONS},
            {"action", A_ACTIONS}, {"reg", A_REGISTERS}, {"registers", A_REGISTERS},
            {"cells", A_CELLS},    {"tags", A_TAGS},     {"tabs", A_TABS}};
        if (auto it = pickers.find(cmd); it != pickers.end()) {
            picker = it->second;
            query = path;
            return;
        }
        bool substitute = line.StartsWith("s/") || line.StartsWith("%s/");
        if (!path.empty() && !substitute) {
            if (cmd != "w" && cmd != "wq" && cmd != "w!" && cmd != "wq!" && cmd != "e" &&
                cmd != "edit") {
                return Error(_("Unknown command."));
            }
        }
        if (!path.empty() && path != "-" && !substitute) {
            wxFileName fn(path);
            fn.Normalize(wxPATH_NORM_TILDE | wxPATH_NORM_ABSOLUTE | wxPATH_NORM_DOTS);
            path = fn.GetFullPath();
        }
        if (cmd == "w" || cmd == "wq" || cmd == "x" || cmd == "w!" || cmd == "wq!") {
            Finish();
            bool write = cmd != "x" || doc.modified;
            if (write) {
                auto old = doc.filename;
                if (path.empty()) { path = old; }
                if (path != old) {
                    if (!wxFileName(path).HasExt()) { path += ".cts"; }
                    if (wxFileName(path).GetExt().Lower() != "cts") {
                        return Error(_("Not a TreeSheets file."));
                    }
                    if (!cmd.EndsWith("!") && wxFileName::Exists(path)) {
                        return Error(_("File exists. Use :w! to overwrite."));
                    }
                    if (!cmd.EndsWith("!") && wxFileExists(System::TmpName(path))) {
                        return Error(_("Autosave exists. Use :w! to overwrite."));
                    }
                    doc.ChangeFileName(path, false);
                }
                bool ok = false;
                message = doc.Save(false, &ok);
                if (!ok) {
                    doc.ChangeFileName(old, false);
                    return Error(message);
                }
            }
            if (cmd == "w" || cmd == "w!") { return; }
            cmd = "q";
        }
        if (cmd == "q" || cmd == "q!") {
            doc.FinishSave();
            if (cmd == "q" && doc.modified) {
                return Error(_("Unsaved changes. Use :q! to discard."));
            }
            if (cmd == "q!") { doc.modified = false; }
            quit = true;
            return;
        }
        if (cmd == "noh" || cmd == "nohlsearch") {
            sys->darkennonmatchingcells = false;
            return;
        }
        long row;
        if (line.ToLong(&row) && row > 0 && row <= s.grid->ys) {
            Finish();
            Remember(Here());
            return Select(s.x, row - 1);
        }
        if (cmd == "sort" || cmd == "sort!") {
            Finish();
            auto before = s;
            if (!Selecting()) {
                s.y = 0;
                s.ys = s.grid->ys;
            }
            if (s.ys > 1) { message = doc.Sort(cmd == "sort!"); }
            mode = Normal;
            Select(before.x, before.y);
            return;
        }
        if (substitute) {
            auto args = wxSplit(line.AfterFirst('/'), '/');
            if (args.size() < 2 || args.size() > 3 || args[0].empty() ||
                (args.size() == 3 && !args[2].empty() && args[2] != "g")) {
                return Error(_("Unknown command."));
            }
            bool range = line[0] != '%' && Selecting() && s.TextEdit();
            int from = range ? s.cursor : 0;
            int to = s.cursorend;
            Finish();
            if (line[0] == '%') {
                doc.CollectCells(doc.root.get());
            } else {
                doc.CollectCellsSel(false);
            }
            bool found = false;
            for (auto *c : doc.itercells) {
                if (!c->parent || c->formula) { continue; }
                auto end = range ? size_t(to) : c->text.t.size();
                for (auto i = c->text.t.find(args[0], from);
                     i != wxString::npos && i + args[0].size() <= end;
                     i = c->text.t.find(args[0], i + args[1].size())) {
                    if (!found) {
                        doc.root->AddUndo(&doc);
                        found = true;
                    }
                    c->text.ReplaceText(i, args[0].size(), args[1]);
                    end = end - args[0].size() + args[1].size();
                    c->text.WasEdited();
                    c->ResetLayout();
                    if (args.size() != 3 || args[2] != "g") { break; }
                }
            }
            if (!found) { return Error(_("No matches for search.")); }
            mode = Normal;
            Select(s.x, s.y);
            return;
        }
        if (cmd == "undo" || cmd == "redo") { return Command(cmd == "undo" ? 26 : 18); }
        if (cmd == "check") {
            Finish();
            message = doc.ToggleCheck(false);
            return;
        }
        if (cmd == "wrap") {
            Finish();
            if (auto error = s.Wrap(&doc); !error.empty()) { return Error(error); }
            mode = Insert;
            returntext = false;
            return;
        }
        if (cmd == "e" || cmd == "edit") {
            Finish();
            auto error = path.empty() ? doc.Action(wxID_OPEN) : sys->LoadDB(path);
            if (!error.empty()) { Error(error); }
            return;
        }
        if (cmd == "new" || cmd == "tabnew") {
            sys->InitDB(1);
            return;
        }
        if (cmd == "sp" || cmd == "vsplit" || cmd == "only") {
            auto *tabs = sys->frame->notebook;
            if (cmd == "only") {
                tabs->UnsplitAll();
            } else if (tabs->GetActiveTabCtrl()->GetPageCount() > 1) {
                tabs->Split(tabs->GetSelection(), cmd == "sp" ? wxBOTTOM : wxRIGHT);
            }
            sys->frame->ReFocus();
            return;
        }
        for (auto &[id, name] : actions) {
            if (cmd != name) { continue; }
            message = doc.Action(id);
            External();
            return;
        }
        return Error(_("Unknown command."));
    }

    void StartPrompt(const wxString &start) {
        prompt = start;
        if (start[0] != ':') {
            oldview = doc.canvas->GetViewStart();
            oldsearch = sys->searchstring;
            oldhighlight = sys->darkennonmatchingcells;
        }
        caret = prompt.size();
        historypos = history.size();
    }

    void Prompt(int k) {
        bool search = prompt[0] != ':';
        if (search) {
            preview = {};
            sys->searchstring = oldsearch;
            sys->darkennonmatchingcells = oldhighlight;
            doc.canvas->Scroll(oldview);
            doc.canvas->Refresh();
        }
        if (k == 27) {
            prompt.clear();
            insertingreg = false;
        } else if (insertingreg || k == 22) {
            insertingreg = false;
            auto value = RegisterText(k == 22 ? '+' : k);
            if (value.empty()) { return Error(_("Empty register.")); }
            Text::FilterControls(value);
            prompt.insert(caret, value);
            caret += value.size();
        } else if (k == 18) {
            insertingreg = true;
        } else if (k == '\t' && !search) {
            picker = A_ACTIONS;
            query = prompt.Mid(1);
            prompt.clear();
        } else if (k == '\r') {
            auto line = std::exchange(prompt, {});
            if (history.empty() || history.back() != line) { history.push_back(line); }
            if (line[0] == ':') {
                Ex(line.Mid(1));
                if (!failed && !picker) {
                    sys->lastcommand = line.Mid(1);
                    sys->frame->UpdateRegisters();
                }
            } else {
                Search(line.Mid(1), reverse = line[0] == '?');
            }
        } else if (k == 21 || k == 23) {
            int start = k == 21 ? 1 : max(1, Word(prompt, caret, 'b'));
            prompt.Remove(start, caret - start);
            caret = start;
        } else if (k == 8) {
            if (caret > 1) {
                prompt.Remove(--caret, 1);
            } else if (prompt.size() == 1) {
                prompt.clear();
            }
        } else if (k == 127) {
            if (caret < prompt.size()) { prompt.Remove(caret, 1); }
        } else if (k == Left || k == Right) {
            caret = clamp(caret + (k == Left ? -1 : 1), 1, int(prompt.size()));
        } else if (k == Home || k == End) {
            caret = k == Home ? 1 : prompt.size();
        } else if (k == Up || k == Down) {
            int step = k == Up ? -1 : 1;
            int i = historypos + step;
            while (i >= 0 && i < history.size() && history[i][0] != prompt[0]) { i += step; }
            if (i >= 0 && i <= history.size()) { historypos = i; }
            prompt = historypos == history.size() ? prompt.Left(1) : history[historypos];
            caret = prompt.size();
        } else if (k >= ' ') {
            prompt.insert(caret++, wxString(wxUniChar(k)));
        }
        if (search && prompt.size() > 1) {
            auto term = prompt.Mid(1);
            sys->searchstring = sys->casesensitivesearch ? term : term.Lower();
            sys->darkennonmatchingcells = true;
            bool last = true;
            auto *match = doc.currentdrawroot->FindNextSearchMatchStart(
                sys->searchstring, nullptr, s.GetCell(), last, prompt[0] == '?', true);
            if (match) {
                preview = doc.CellRect(match);
                auto before = s;
                s = match->parent->grid->FindCell(match);
                doc.ScrollIfSelectionOutOfView();
                s = before;
            }
        }
    }

    void Command(int k) {
        int n = min(1000000LL, 1LL * max(count, 1) * max(multiplier, 1));
        bool text = s.TextEdit();
        if (!Selecting()) {
            x = text ? min(s.cursor, max(0, s.MaxCursor() - 1)) : s.x;
            y = s.y;
        }
        if (k == 27) {
            if (!pending.empty()) { return; }
            doc.ClearMultiSel();
            if (Selecting()) {
                mode = Normal;
                if (text) {
                    Cursor(x);
                } else {
                    Select(x, y);
                }
            } else if (text) {
                Finish();
            } else {
                Select(s.x, s.y);
                sys->darkennonmatchingcells = false;
            }
            return;
        }
        if (Grouping() && text) { return Error(_("Select a cell or a block.")); }
        if ((op == '+' && prefix) || (k < Forward && (op || prefix))) {
            return Error(_("Unknown command."));
        }
        if (prefix == '"') {
            if (!(k >= 'a' && k <= 'z') && !(k >= 'A' && k <= 'Z') && !(k >= '0' && k <= '9') &&
                (k < ' ' || wxString("\"_+*-.%:/").Find(wxUniChar(k)) < 0)) {
                return Error(_("Unknown command."));
            }
            reg = k;
            return;
        }
        if (prefix == 'm' || prefix == '\'' || prefix == '`') {
            if (prefix == 'm' && k >= 'a' && k <= 'z') {
                marks[k] = Here();
            } else if (k == prefix && !back.empty()) {
                auto pos = back.back();
                if (!Jump(pos)) { return Error(_("No matching cell found!")); }
            } else if (!marks.contains(k) || !Jump(marks.at(k))) {
                return Error(_("No matching cell found!"));
            }
            return;
        }
        if (prefix == '[' || prefix == ']') {
            if (op || k != prefix) { return Error(_("Unknown command.")); }
            if (Selecting()) { return; }
            Finish();
            x = s.x;
            y = s.y;
            return Motion(k == '[' ? 'b' : 'w', n);
        }
        if (prefix == 'Z') {
            if (k == 'Z' || k == 'Q') { return Ex(k == 'Z' ? "x" : "q!"); }
            return Error(_("Unknown command."));
        }
        if (prefix == 'i' || prefix == 'a') {
            if (!text) {
                if (k == 'r' || k == 'c' || k == 'g') {
                    ax = x;
                    ay = y;
                    mode = k == 'r' ? Rows : k == 'c' ? Columns : Visual;
                    if (k == 'g') {
                        ax = ay = 0;
                        Select(s.grid->xs - 1, s.grid->ys - 1);
                    } else {
                        Select(x + (k == 'c' ? n - 1 : 0), y + (k == 'r' ? n - 1 : 0));
                    }
                    if (op) { Operate(); }
                    return;
                }
                if (Grouping()) { return Error(_("Select a cell or a block.")); }
                if (!s.GetCell()) { return Error(doc.OneCell()); }
                s.EnterEdit(&doc);
                doc.OnIdle();
                x = 0;
                direct = true;
            }
            Object(k, prefix == 'a', n);
            if (direct && (failed || mode == Normal)) { Finish(); }
            return;
        }
        if (prefix == 'r') {
            if (!text) { return Error(doc.OneCell()); }
            if (Selecting()) {
                x = s.cursor;
                n = s.cursorend - s.cursor;
                mode = Normal;
            }
            if (k < 32 || k == 127 || x + n > s.MaxCursor()) {
                return Error(_("No text selected."));
            }
            s.GetCell()->AddUndo(&doc, true);
            auto &t = s.GetCell()->text;
            t.ReplaceText(x, n, wxString(wxUniChar(k), n));
            t.WasEdited();
            return Cursor(x + n - 1);
        }
        if (prefix == 'f' || prefix == 'F' || prefix == 't' || prefix == 'T') {
            findkey = prefix;
            target = k;
            return Motion(';', n);
        }
        if ((prefix == 'z' && (k == 'i' || k == 'u')) ||
            (!prefix && !op && (k == '\t' || k == BackTab))) {
            auto before = s;
            doc.Zoom(k == '\t' || k == 'i' ? n : -n);
            if (!s.EqLoc(before)) {
                mode = Normal;
                Select(s.x, s.y);
            }
            return;
        }
        if (prefix == 'z') {
            if (k == 'a' || k == 'o' || k == 'c' || k == 'M' || k == 'R') {
                Finish();
                if (k == 'M' || k == 'R') {
                    auto before = s;
                    doc.SetSelect(s.grid->SelectAll());
                    doc.Action(k == 'M' ? A_FOLDALL : A_UNFOLDALL);
                    doc.SetSelect(before);
                } else if (k == 'a') {
                    doc.Action(A_FOLD);
                } else {
                    doc.CollectCellsSel(false);
                    for (auto *c : doc.itercells) {
                        if (c->grid && c->grid->folded != (k == 'c')) {
                            c->AddUndo(&doc, Selection(), false);
                            c->grid->folded = k == 'c';
                        }
                    }
                }
                return;
            }
            if (k == 'z' || k == 't' || k == 'b') {
                auto r = s.grid->GetRect(&doc, s);
                auto size = doc.canvas->GetClientSize();
                int offset = k == 't' ? 0 : k == 'b' ? size.y - r.height : (size.y - r.height) / 2;
                doc.canvas->Scroll(max(0, r.x + (r.width - size.x) / 2), max(0, r.y - offset));
                return;
            }
            return Error(_("Unknown command."));
        }
        if (!prefix && !op && text && Selecting() && (k == 'j' || k == 'k')) { prefix = 'g'; }
        if (!op && !Selecting() && ((prefix == 'g' && k == 'g') || (!prefix && k == 'G'))) {
            auto grid = doc.root->grid;
            Selection dest(grid, 0, 0, 1, 1);
            if (count) {
                dest.x = min(s.x, grid->xs - 1);
                dest.y = min(n, grid->ys) - 1;
            } else if (k == 'G') {
                while (grid && (grid == doc.root->grid || !grid->folded)) {
                    dest = {grid, grid->xs - 1, grid->ys - 1, 1, 1};
                    grid = dest.GetCell()->grid;
                }
            }
            if (text || !s.EqLoc(dest)) { Remember(Here()); }
            Finish();
            doc.Zoom(0, true);
            doc.SetSelect(dest);
            return doc.ScrollOrZoom(true);
        }
        if (prefix == 'g') {
            if (k == 'g') { return Motion(text ? '0' : 'g', n); }
            if (op) { return Error(_("Unknown command.")); }
            if (k == 'c' && !text) {
                if (!Selecting()) {
                    ax = x;
                    ay = y;
                }
                mode = mode == Columns ? Normal : Columns;
                return Select(x + (mode == Columns ? n - 1 : 0), y);
            }
            if (k == 'm' && !text && !Selecting() && s.GetCell()) {
                auto &extra = doc.multisel;
                if (!std::erase_if(extra, [&](auto &p) { return p.EqLoc(s); })) {
                    extra.push_back(s);
                }
                doc.multiselanchor = s;
                doc.canvas->Refresh();
                return;
            }
            if (k == 's' || k == '"') {
                if (playing || replaying) { return Error(_("Unknown command.")); }
                picker = k == 's' ? A_CELLS : A_REGISTERS;
                return;
            }
            if (k == 'j' || k == 'k') {
                if (!text) { return Motion(Selecting() ? k : k == 'k' ? 'b' : 'w', n); }
                auto &label = s.GetCell()->text;
                vector<int> lines;
                int at = 0;
                while (at < s.MaxCursor()) {
                    lines.push_back(at);
                    label.GetLine(at, s.grid->colwidths[s.x]);
                }
                if (lines.empty()) { return; }
                int line = upper_bound(lines.begin(), lines.end(), x) - lines.begin() - 1;
                int dest = line;
                Repeat(n, dest,
                       [&] { dest = clamp(dest + (k == 'j' ? 1 : -1), 0, int(lines.size()) - 1); });
                int end = dest + 1 < lines.size() ? lines[dest + 1] : s.MaxCursor();
                return Cursor(min(lines[dest] + x - lines[line], end - 1));
            }
            if (k == 'H' || k == 'L') { return Branch(k == 'H' ? 'E' : 'e', g_max_depth); }
            if (k == 'J' || k == 'K') { return MoveRows(k == 'J' ? n : -n); }
            if (k == '>' || k == '<') { return Indent(k == '>', n); }
            if (k == 1 || k == 24) {
                op = k;
                return Operate();
            }
            if (k == 'v') {
                auto pos = lastvisual;
                if (!Jump(pos, false)) { return Error(_("No matching cell found!")); }
                mode = lastmode;
                ax = s.TextEdit() ? s.cursor : s.x;
                ay = s.y;
                return s.TextEdit() ? Cursor(lastx) : Select(lastx, lasty);
            }
            if (k == 'i') {
                auto it = marks.find('^');
                if (it == marks.end() || !Jump(it->second)) {
                    return Error(_("No matching cell found!"));
                }
                mode = Insert;
                returntext = false;
                s.cursor = s.cursorend = min(it->second.cursor, s.MaxCursor());
                sequence = {'i'};
                startedtext = true;
                return;
            }
            if (k == 't' || k == 'T') {
                if (count && k == 't') {
                    auto *tabs = sys->frame->notebook;
                    if (n <= tabs->GetPageCount()) { tabs->SetSelection(n - 1); }
                } else {
                    sys->frame->CycleTabs(k == 't' ? 1 : -1);
                }
                return;
            }
            if (k == 'f' || k == 'x') {
                message = doc.Action(k == 'f' ? A_BROWSEF : A_BROWSE);
                return;
            }
            if (k != 'o' && k != 'O') { return Error(_("Unknown command.")); }
        }
        if (k == Left || (k == 8 && op != '+')) { k = 'h'; }
        if (k == Right) { k = 'l'; }
        if (k == Down) { k = 'j'; }
        if (k == Up) { k = 'k'; }
        if (k == Home) { k = '0'; }
        if (k == End) { k = '$'; }
        if (op == '+') {
            int cols = k == 'h' || k == 'l' || k == '+' ? n : 0;
            int rows = k == 'j' || k == 'k' || k == '+' ? n : 0;
            if (!cols && !rows) { return Error(_("Unknown command.")); }
            auto &g = *s.grid;
            if (int64_t(g.xs + cols) * (g.ys + rows) > g_max_grid_cells) {
                return Error(_("Grid too large."));
            }
            g.cell->AddUndo(&doc, Selection(), false);
            if (cols) { g.InsertCells(s.x + (k != 'h'), -1, cols, 0); }
            if (rows) { g.InsertCells(-1, s.y + (k != 'k'), 0, rows); }
            return Select(s.x + (k == 'h' ? n : 0), s.y + (k == 'k' ? n : 0));
        }
        if ((!op || k == op) && (k == '>' || k == '<')) { return Group(k == '>', n); }
        if (op && k == op) {
            if (text) {
                s.SelAll();
            } else {
                ax = x;
                ay = y;
                mode = Rows;
                Select(x, y + n - 1);
            }
            return Operate();
        }
        if (op) { return Motion(k, n); }
        switch (k) {
            case '\\':
                if (playing || replaying) { return Error(_("Unknown command.")); }
                picker = A_ACTIONS;
                return;
            case ':':
            case '/':
            case '?': return StartPrompt(wxUniChar(k));
            case '*':
            case '#': {
                if (!s.GetCell()) { return Error(doc.OneCell()); }
                auto term = s.GetCell()->text.t;
                if (text && !term.empty()) {
                    if (!Selecting()) { Object('w', false, 1); }
                    term = term.Mid(s.cursor, s.cursorend - s.cursor);
                }
                if (term.empty()) { return Error(_("No text to search for.")); }
                return Search(term, reverse = k == '#', n);
            }
            case 'n':
            case 'N': return Search({}, reverse != (k == 'N'), n);
            case 15:
            case Forward: {
                auto &src = k == 15 ? back : forward;
                auto &dst = k == 15 ? forward : back;
                Repeat(n, s, [&] {
                    auto now = Here();
                    while (!src.empty()) {
                        auto pos = std::move(src.back());
                        src.pop_back();
                        if (now != pos && Jump(pos, false)) {
                            dst.push_back(std::move(now));
                            return;
                        }
                    }
                });
                return;
            }
            case 1:
            case 24: op = k; return Operate();
            case 12: return Ex("noh");
            case 'u':
            case 26:
            case 18: {
                if (Selecting() && k == 'u') {
                    op = 'u';
                    return Operate();
                }
                auto previous = s;
                auto shape = mode;
                Finish();
                mode = Normal;
                loop(i, n) {
                    message = doc.Action(k == 18 ? wxID_REDO : wxID_UNDO);
                    if (!message.empty()) {
                        Error(message);
                        break;
                    }
                }
                if (!text) {
                    Finish();
                } else if (s.TextEdit()) {
                    Cursor(s.cursor);
                }
                if (shape >= Visual && !text && s.grid && s.xs == previous.xs &&
                    s.ys == previous.ys) {
                    mode = shape;
                    int dx = s.x - previous.x, dy = s.y - previous.y;
                    ax += dx;
                    ay += dy;
                    return Select(x + dx, y + dy);
                }
                if (s.grid && !s.Thin() && !s.GetCell()) { Select(s.x, s.y); }
                return;
            }
            case 'f':
            case 'F':
                if (playing || replaying) { return Error(_("Unknown command.")); }
                return ShowHints(k);
            case '\r':
                if (text) {
                    mode = Normal;
                    Finish();
                    return;
                }
                if (!s.GetCell()) { return Error(doc.OneCell()); }
                mode = s.GetCell()->HasText() || s.GetCell()->formula ? Normal : Insert;
                if (mode == Insert) { sequence = {'i'}; }
                returntext = false;
                s.EnterEdit(&doc);
                doc.OnIdle();
                return Cursor(0);
            case 'i':
            case 'a':
            case 'I':
            case 'A':
            case 'R': {
                if (Selecting() && !text && (k == 'I' || k == 'A')) {
                    if (s.GetFirst()->formula) { return Error(doc.OneCell()); }
                    fill = s;
                    prepend = k == 'I';
                    original = s.GetFirst()->text.t;
                    mode = Normal;
                    Select(s.x, s.y);
                }
                if (!s.GetCell()) { return Error(doc.OneCell()); }
                returntext = text;
                if (!text) {
                    s.EnterEdit(&doc);
                    doc.OnIdle();
                    x = 0;
                }
                mode = k == 'R' ? Replace : Insert;
                int pos = k == 'A' || (k == 'a' && !text) ? s.MaxCursor()
                          : k == 'I'                      ? 0
                                                          : min(x + (k == 'a'), s.MaxCursor());
                if (k == 'I' && !fill.grid) {
                    while (pos < s.MaxCursor() && wxIsspace(s.GetCell()->text.t[pos])) { pos++; }
                }
                s.cursor = s.cursorend = pos;
                return;
            }
            case 'o':
            case 'O': {
                if (Selecting()) {
                    swap(x, ax);
                    if (k == 'o' || mode != Visual || text) { swap(y, ay); }
                    return text ? Cursor(x) : Select(x, y);
                }
                Finish();
                auto &g = *s.grid;
                bool col = prefix == 'g';
                if (int64_t(g.xs + (col ? n : 0)) * (g.ys + (col ? 0 : n)) > g_max_grid_cells) {
                    return Error(_("Grid too large."));
                }
                g.cell->AddUndo(&doc, Selection(), false);
                int at = (col ? s.x : s.y) + (k == 'o');
                if (col) {
                    g.InsertCells(at, -1, n, 0);
                    Select(at, s.y);
                } else {
                    g.InsertCells(-1, at, 0, n);
                    Select(s.x, at);
                }
                s.EnterEdit(&doc);
                mode = Insert;
                returntext = false;
                return;
            }
            case 'v':
            case 'V':
            case 22: {
                Mode next = k == 'V' && !text ? Rows : Visual;
                if (!Selecting()) {
                    ax = x;
                    ay = y;
                    (next == Rows ? y : x) += n - 1;
                }
                if (text && k == 'V' &&
                    (!Selecting() || s.cursor || s.cursorend != s.MaxCursor())) {
                    mode = Visual;
                    ax = 0;
                    x = max(0, s.MaxCursor() - 1);
                } else {
                    mode = mode == next ? Normal : next;
                }
                return text ? Cursor(x) : Select(x, y);
            }
            case 'U':
                if (!Selecting()) { return Error(_("Unknown command.")); }
                op = 'U';
                return Operate();
            case 'X':
                if (Selecting()) {
                    op = 'd';
                    return Operate();
                }
                op = 'd';
                return Motion('h', n);
            case 's':
                if (!Selecting() && !text && n == 1 && s.GetCell()) {
                    s.EnterEdit(&doc);
                    doc.OnIdle();
                    s.SelAll();
                    direct = true;
                    op = 'c';
                    return Operate();
                }
                [[fallthrough]];
            case '~':
            case 'x':
            case 127:
            case 'd':
            case 'c':
            case 'y':
                op = k == '~' || k == 'y' ? k : k == 'c' || k == 's' ? 'c' : 'd';
                if (!Selecting()) {
                    if (text) {
                        s.cursorend = min(s.MaxCursor(), s.cursor + n);
                    } else {
                        s.xs = min(n, s.grid->xs - s.x);
                        s.ys = 1;
                    }
                }
                return Operate();
            case 'Y':
            case 'C':
            case 'D':
                op = k == 'Y' ? 'y' : k == 'C' ? 'c' : 'd';
                if (Selecting()) { return Operate(); }
                return Motion('$', 1);
            case 'p':
            case 'P': return Put(k == 'p', n);
            case 'e':
            case 'E':
                if (text) { return Motion(k, n); }
                if (Selecting()) { return Motion(k == 'e' ? 'w' : 'b', n); }
                [[fallthrough]];
            case Child: return Branch(k, n);
            case -'h':
            case -'j':
            case -'k':
            case -'l':
            case -'H':
            case -'J':
            case -'K':
            case -'L': {
                if ((Selecting() && text) || doc.MultiSel()) {
                    return Error(_("Select a cell or a block to move."));
                }
                Finish();
                if (!Selecting()) { return MoveCell(-k, n); }
                int dx = (k == -'l' || k == -'L') - (k == -'h' || k == -'H');
                int dy = (k == -'j' || k == -'J') - (k == -'k' || k == -'K');
                n = min(n, dx ? (dx < 0 ? s.x : s.grid->xs - s.x - s.xs)
                              : (dy < 0 ? s.y : s.grid->ys - s.y - s.ys));
                if (!n) { return; }
                s.grid->cell->AddUndo(&doc, Selection(), false);
                Repeat(n, s, [&] {
                    s.grid->Move(dx, dy, s);
                    s.x += dx;
                    s.y += dy;
                });
                if (dx) { loop(j, s.ys) loop(i, s.grid->xs) s.grid->C(i, s.y + j)->Reset(); }
                ax += dx * n;
                ay += dy * n;
                Select(x + dx * n, y + dy * n);
                return;
            }
            case ' ': return Ex("check");
            case 2:
            case 4:
            case 6:
            case 21: {
                if (text) {
                    Finish();
                    x = s.x;
                    y = s.y;
                }
                bool down = k == 4 || k == 6;
                int direction = down ? 1 : -1;
                int height = doc.canvas->GetClientSize().y / (k == 2 || k == 6 ? 1 : 2);
                auto &rows = s.grid->rowoffsets;
                if (!count && rows.size() == s.grid->ys) {
                    int target = rows[y] + height * direction;
                    int dest = lower_bound(rows.begin(), rows.end(), target) - rows.begin();
                    n = max(1, abs(dest - y));
                }
                int start = y;
                auto grid = s.grid;
                if (!count) { n = min(n, max(1, down ? grid->ys - y - 1 : y)); }
                Motion(down ? 'j' : 'k', n);
                if (grid == s.grid && rows.size() == grid->ys) {
                    doc.ScrollBy(0, rows[y] - rows[start]);
                }
                return;
            }
            case 'H':
            case 'J':
            case 'K':
            case 'L':
            case 'j':
            case 'k':
                if (text) {
                    mode = Normal;
                    Finish();
                    x = s.x;
                    y = s.y;
                }
                [[fallthrough]];
            default: return Motion(k, n);
        }
    }

    void Key(int k) {
        message.clear();
        failed = false;
        if (!hints.empty()) { return HintKey(k); }
        if (!Typing() && prompt.empty() && !prefix && !op && k == 'q' && recording) {
            recording = 0;
            Reset();
            sequence.clear();
            return;
        }
        if (recording && !playing && !replaying) {
            if (!Typing() && !s.TextEdit() && !prefix && !op && prompt.empty() &&
                (k == 'f' || k == 'F')) {
                recording = 0;
            } else {
                sys->macros[recording].push_back(k);
                sys->frame->UpdateRegisters();
            }
        }
        if (!s.grid) { doc.SetSelect({doc.WalkPath(doc.drawpath)->grid, 0, 0, 1, 1}); }
        if (!s.grid) { return Error(doc.NoSel()); }
        if ((mode == Normal && !s.Thin() && !s.GetCell()) || (Typing() && !s.TextEdit()) ||
            (Selecting() && s.TextEdit() && x > s.MaxCursor()) ||
            (Selecting() && !s.TextEdit() && (x >= s.grid->xs || y >= s.grid->ys))) {
            External();
        }
        if (sequence.empty()) {
            recordable = mode == Normal && prompt.empty();
            startedtext = s.TextEdit();
            direct = false;
        }
        if (!Typing() && prompt.empty() && !prefix && !op &&
            (k == ':' || k == '/' || k == '?' || k == 'u' || k == 18)) {
            recordable = false;
        }
        bool dot = k == '.' && mode == Normal && !prefix && !op && prompt.empty();
        if (dot || prefix == 'q' || prefix == '@') {
            int action = prefix;
            int times = max(1, count);
            Reset();
            sequence.clear();
            if (k == 27) { return; }
            bool text = s.TextEdit();
            vector<int> keys;
            if (dot) {
                if (replaying || repeat.empty()) { return Error(_("Nothing to repeat.")); }
                if (repeattext && !text) {
                    if (!s.GetCell()) { return Error(doc.OneCell()); }
                    s.EnterEdit(&doc);
                    doc.OnIdle();
                    Cursor(0);
                } else if (!repeattext) {
                    Finish();
                }
                keys = repeat;
            } else {
                if (k == '@' && action == '@') { k = lastmacro; }
                bool append = k >= 'A' && k <= 'Z';
                if (append) { k += 'a' - 'A'; }
                if (playing || k < 'a' || k > 'z') { return Error(_("Unknown command.")); }
                if (action == 'q') {
                    if (append && sys->registers.contains(k)) {
                        return Error(_("Register types differ."));
                    }
                    sys->registers.erase(k);
                    recording = k;
                    if (!append) {
                        sys->macros[k].clear();
                        sys->frame->UpdateRegisters();
                    }
                    return;
                }
                auto it = sys->macros.find(k);
                if (it == sys->macros.end() || it->second.empty()) {
                    return Error(_("Empty register."));
                }
                lastmacro = k;
                keys = it->second;
            }
            auto &active = dot ? replaying : playing;
            active = true;
            int generation = doc.undolist.empty() ? 0 : doc.undolist.back()->generation + 1;
            while (times-- && !failed && (!dot || s.TextEdit() == repeattext)) {
                for (auto key : keys) {
                    Key(key);
                    if (failed) { break; }
                }
            }
            active = false;
            if (dot && !text && s.TextEdit()) {
                Finish();
                doc.canvas->Refresh();
            }
            for (auto i = doc.undolist.rbegin();
                 i != doc.undolist.rend() && (*i)->generation >= generation; ++i) {
                (*i)->generation = generation;
            }
            return;
        }
        if (prefix == 'g' && !op && (k == 'u' || k == 'U' || k == '~')) {
            prefix = 0;
            op = k;
            if (!Selecting()) {
                multiplier = std::exchange(count, 0);
                pending += wxUniChar(k);
                sequence.push_back(k);
                return;
            }
        }
        if ((prefix == ']' || prefix == '[') && (k == 'f' || k == 't')) {
            prefix = prefix == ']' ? k : k - 'a' + 'A';
            pending += wxUniChar(k);
            sequence.push_back(k);
            return;
        }
        if (!Typing() && prompt.empty() && !prefix && k != 27) {
            if (k >= (count ? '0' : '1') && k <= '9') {
                count = min(1000000, count * 10 + k - '0');
                pending += wxUniChar(k);
                sequence.push_back(k);
                return;
            }
            if (!op && !Selecting() &&
                (k == 'd' || k == 'c' || k == 'y' || k == '>' || k == '<' ||
                 (k == '+' && !s.TextEdit()))) {
                op = k;
                multiplier = std::exchange(count, 0);
                pending += wxUniChar(k);
                sequence.push_back(k);
                return;
            }
            if (k == 'g' || k == '[' || k == ']' ||
                (s.TextEdit() && (k == 'f' || k == 'F' || k == 't' || k == 'T')) ||
                (!op && (k == 'z' || k == '"' || k == 'm' || k == '\'' || k == '`' || k == 'Z' ||
                         k == 'q' || k == '@' || (s.TextEdit() && k == 'r'))) ||
                ((op || Selecting()) && (k == 'i' || k == 'a'))) {
                prefix = k;
                pending += wxUniChar(k);
                sequence.push_back(k);
                return;
            }
        }
        auto before = doc.undolist.empty() ? nullptr : doc.undolist.back().get();
        auto prior = s;
        auto redraw = doc.BeforeSelect();
        bool highlight = sys->darkennonmatchingcells;
        if (Selecting() && prompt.empty()) {
            lastvisual = Here();
            lastmode = mode;
            lastx = x;
            lasty = y;
            if (s.TextEdit()) {
                lastvisual.cursor = ax;
            } else {
                lastvisual.path[0] = {ax, ay};
                lastvisual.mark = 0;
            }
        }
        auto typing = Typing();
        auto command = !prompt.empty();
        sequence.push_back(k);
        doc.undogroup = typing && changed && doc.modified ? 2 : 1;
        if (command) {
            Prompt(k);
        } else if (typing) {
            Type(k);
        } else if (playing && (k == ':' || prefix == 'Z' ||
                               (prefix == 'g' && (k == 't' || k == 'T' || k == 'x' || k == 'f')))) {
            Error(_("Unknown command."));
        } else if (Selecting() && (op == 'u' || op == 'U' || op == '~')) {
            Operate();
        } else {
            if (s.Thin() && !op && !prefix && (k == 8 || k == 127)) {
                message = doc.Action(k == 8 ? A_BACKSPACE : A_DELETE);
                recordable = false;
            } else {
                if (s.Thin()) {
                    if (!prefix && !op && (k == 'i' || k == 'a' || k == '\r')) {
                        s.ThinExpand(&doc);
                    } else {
                        mode = Normal;
                        Select(s.x, s.y);
                    }
                }
                Command(k);
            }
        }
        doc.undogroup = 0;
        if (!hints.empty()) { return; }
        bool moving = Selecting() && (k < Forward || k == 26 || k == 18 ||
                                      (prefix == 'g' && (k == 'J' || k == 'K')));
        if (!doc.multisel.empty() && !s.EqLoc(prior)) {
            doc.multiselanchor = s;
            doc.canvas->Refresh();
        }
        if (prefix == '"' && !failed && k != 27) {
            prefix = 0;
            pending += wxUniChar(k);
            return;
        }
        Reset();
        if ((!command || Typing()) && k != 3 && (typing || (k != 'u' && k != 18 && k != 26)) &&
            !doc.undolist.empty() && doc.undolist.back().get() != before) {
            changed = true;
            auto &item = *doc.undolist.back();
            if (!typing && prior.xs == 1 && prior.ys == 1 && prior.grid == item.sel.grid) {
                item.sel = prior;
            }
        }
        if (moving) {
            changed = false;
            sequence.clear();
        } else if (changed && Selecting()) {
            mode = Normal;
            if (s.TextEdit()) {
                Cursor(x);
            } else {
                Select(x, y);
            }
        }
        if (!Typing() && (failed || !Selecting())) {
            if (changed && recordable && !failed && !replaying) {
                repeat = std::move(sequence);
                repeattext = startedtext;
            }
            changed = false;
            sequence.clear();
        }
        if (!prompt.empty() || quit) { return; }
        if (sys->frame->GetCurrentTab() != doc.canvas ||
            (typing && k >= ' ' && k != 127 && Typing())) {
            return;
        }
        doc.OnIdle();
        if (doc.currentdrawroot->sx == 0) { doc.UpdateLayout(); }
        doc.ScrollIfSelectionOutOfView();
        if (highlight != sys->darkennonmatchingcells || command || k == 'n' || k == 'N') {
            doc.canvas->Refresh();
        } else {
            doc.RefreshSelect(redraw);
        }
        sys->frame->UpdateStatus(s, true);
    }
};
