struct TSCanvas : public wxScrolledCanvas {
    TSFrame *frame;
    unique_ptr<Document> doc {nullptr};
    int mousewheelaccum {0};
    bool lastrmbwaswithctrl {false};
    wxPoint lastmousepos;
    double zoomgesturebase {1.0};
    bool showmap {false};
    wxBitmap minimap;
    wxRect mapview, maparea;
    wxPoint mapmouse {-1, -1};
    vector<pair<wxRect, wxPoint>> neighbors;
    vector<pair<weak_ptr<Grid>, int>> mapcells;
    bool mapdrag {false};
    int maplayout {-1};
    // Scrolls while a selection is dragged beyond the edge of the canvas, which the pointer
    // standing still out there doesn't report motion events for.
    wxTimer autoscrolltimer;
    // Only a drag started on the canvas autoscrolls, not one that resizes the window.
    bool pressedoncanvas {false};

    TSCanvas(TSFrame *fr, wxWindow *parent, const wxSize &size = wxDefaultSize)
        : wxScrolledCanvas(parent, wxID_ANY, wxDefaultPosition, size,
                           wxScrolledWindowStyle | wxWANTS_CHARS | wxFULL_REPAINT_ON_RESIZE),
          frame(fr),
          autoscrolltimer(this) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetBackgroundColour(*wxWHITE);
        DisableKeyboardScrolling();
        // Without this, canvas does its own scrolling upon mousewheel events, which
        // interferes with our own.
        EnableScrolling(false, false);
        // Enable pinch-to-zoom (magnify) gestures where the platform supports them
        // (macOS trackpads, touch screens). A harmless no-op elsewhere.
        EnableTouchEvents(wxTOUCH_ZOOM_GESTURE);

        Bind(wxEVT_MOUSEWHEEL, &TSCanvas::OnMouseWheel, this);
        Bind(wxEVT_GESTURE_ZOOM, &TSCanvas::OnZoomGesture, this, wxID_ANY);
        Bind(wxEVT_PAINT, &TSCanvas::OnPaint, this);
        Bind(wxEVT_MOTION, &TSCanvas::OnMotion, this);
        Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent &) {
            mapdrag = false;
            MapHover({-1, -1});
        });
        Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &me) {
            MapHover({-1, -1});
            if (DragsBeyondEdge(me)) {
                StartAutoScroll();
            } else {
                doc->SetHoverShade(wxRect());
            }
            me.Skip();
        });
        Bind(wxEVT_TIMER, &TSCanvas::OnAutoScroll, this);
        Bind(wxEVT_LEFT_DOWN, &TSCanvas::OnLeftDown, this);
        Bind(wxEVT_LEFT_UP, &TSCanvas::OnLeftUp, this);
        Bind(wxEVT_RIGHT_DOWN, &TSCanvas::OnRightDown, this);
        Bind(wxEVT_LEFT_DCLICK, &TSCanvas::OnLeftDoubleClick, this);
        Bind(wxEVT_CHAR_HOOK, &TSCanvas::OnHook, this);
        Bind(wxEVT_CHAR, &TSCanvas::OnChar, this);
        Bind(wxEVT_KEY_DOWN, &TSCanvas::OnKeyDown, this);
#ifdef __WXMAC__
        // The menu bar flashes its title for every shortcut it handles, which is distracting
        // for keys like the arrows or ENTER. Leave only CMD+character shortcuts to it,
        // OnKeyDown() runs the others.
        Bind(wxEVT_ACCELERATOR_KEY, [](wxAcceleratorKeyEvent &ae) {
            if (ae.CmdDown() && wxIsprint(ae.GetUnicodeKey())) { ae.UseAccelerator(); }
        });
#endif
        Bind(wxEVT_KEY_UP, &TSCanvas::OnKeyUp, this);
        Bind(wxEVT_KILL_FOCUS, &TSCanvas::OnKillFocus, this);
        Bind(wxEVT_CONTEXT_MENU, &TSCanvas::OnContextMenuClick, this);
        Bind(wxEVT_SIZE, &TSCanvas::OnSize, this);
        Bind(wxEVT_IDLE, [this](wxIdleEvent &ie) {
            if (doc) {
                doc->OnIdle();
                if (frame != nullptr && frame->GetCurrentTab() == this) {
                    frame->UpdateFormulaBar(doc.get());
                    frame->ShowMode(doc.get());
                }
            }
            ie.Skip();
        });
    }

    ~TSCanvas() override { frame = nullptr; }

    wxRect MapArea(wxRect sel) const {
        auto size = GetClientSize();
        int gap = FromDIP(8);
        auto *view = doc->currentdrawroot;
        bool detail = !sel.IsEmpty() && size.y >= FromDIP(190) &&
                      (view->parent || double(sel.width) * mapview.width < gap * double(view->sx) ||
                       double(sel.height) * mapview.height < gap * double(view->sy));
        int w = minimap.GetWidth() + 3 * gap;
        int h = minimap.GetHeight() + 3 * gap + (detail ? 7 * gap : 0);
        if (size.y >= FromDIP(120)) { h += 3 * gap; }
        wxRect area(size.x - w - gap, gap, w, h);
        auto pos = GetViewStart() - wxPoint(doc->centerx, doc->centery);
        double scale = doc->currentviewscale;
        wxRect screen(wxRound(sel.x * scale) - pos.x, wxRound(sel.y * scale) - pos.y,
                      wxRound(sel.width * scale), wxRound(sel.height * scale));
        if (screen.Inflate(gap).Intersects(area)) { area.y = size.y - area.height - gap; }
        return area;
    }

    Selection MapCell(wxPoint p) const {
        if (maplayout != doc->layouts || !maparea.Contains(p)) { return {}; }
        for (auto &[tile, pos] : neighbors) {
            auto &grid = doc->selected.grid;
            if (tile.Contains(p) && grid && pos.x < grid->xs && pos.y < grid->ys) {
                return {grid, pos.x, pos.y, 1, 1};
            }
        }
        int pad = 3 * FromDIP(8) / 2;
        p -= maparea.GetPosition() + wxPoint(pad, pad);
        if (!wxRect(minimap.GetSize()).Contains(p)) { return {}; }
        auto &[ref, i] = mapcells[p.y * minimap.GetWidth() + p.x];
        auto grid = ref.lock();
        if (!grid || i >= grid->cells.size()) { return {}; }
        return {grid, i % grid->xs, i / grid->xs, 1, 1};
    }

    void MapHover(wxPoint p) {
        if (!maparea.Contains(p)) { p = {-1, -1}; }
        if (p == mapmouse) { return; }
        mapmouse = p;
        auto dest = MapCell(p);
        doc->SetHoverShade({});
        doc->SetHoverNote({});
        doc->SetHoverCursor(dest.grid ? wxCURSOR_HAND : wxCURSOR_NONE);
        if (!maparea.IsEmpty()) { RefreshRect(maparea, false); }
    }

    void DrawMap(wxDC &dc) {
        auto *view = doc->currentdrawroot;
        auto size = GetClientSize();
        if (!view || !view->sx || !view->sy || min(size.x, size.y) < FromDIP(64)) {
            maparea = {};
            return;
        }
        auto project = [](wxRect r, Cell *root, wxRect target) {
            double dx = double(target.width) / root->sx, dy = double(target.height) / root->sy;
            return wxRect(target.x + wxRound(r.x * dx), target.y + wxRound(r.y * dy),
                          max(1, wxRound(r.width * dx)), max(1, wxRound(r.height * dy)));
        };
        if (maplayout != doc->layouts) {
            auto *root = doc->root.get();
            auto *focus = root;
            unique_ptr<Cell> copy;
            if (view != root) {
                copy = root->Clone(nullptr);
                root = focus = copy.get();
                loopvrev(i, doc->drawpath) {
                    auto &s = doc->drawpath[i];
                    focus->grid->folded = false;
                    focus = focus->grid->C(s.x, s.y).get();
                }
                if (focus->grid) { focus->grid->folded = false; }
                auto bias = std::exchange(doc->pathscalebias, 0);
                doc->ResetFont(dc);
                root->LazyLayout(doc.get(), dc, 0, root->ColWidth(), false);
                root->AlignContent(doc.get());
                doc->pathscalebias = bias;
            }
            int w = min(FromDIP(256), size.x / 3), h = min(FromDIP(168), size.y / 3);
            double scale = min(double(w) / root->sx, double(h) / root->sy);
            w = max(min(w, FromDIP(128)), wxRound(root->sx * scale));
            h = max(min(h, FromDIP(64)), wxRound(root->sy * scale));
            minimap = wxBitmap(w, h);
            wxMemoryDC mapdc(minimap);
            mapdc.SetBackground(wxBrush(LightColor(doc->Background())));
            mapdc.Clear();
            wxPen line(LightColor(0xd4c7bc));
            wxBrush ink(LightColor(0x857364));
            // Index the rendered pixels, not every cell in the sheet. Layout may come from a
            // temporary clone when zoomed, so follow the same path in the live document.
            mapcells.assign(w * h, {});
            auto draw = [&](auto &self, Cell *p, Cell *live, int x, int y, Cell *base,
                            wxRect target) -> void {
                if (!p->GridShown(doc.get())) { return; }
                loopv(i, p->grid->cells) {
                    auto &c = p->grid->cells[i];
                    int cx = x + c->ox, cy = y + c->oy;
                    auto r = project({cx, cy, c->sx, c->sy}, base, target);
                    auto hit = wxRect(0, 0, w, h).Intersect(r);
                    for (int row = hit.y; row < hit.y + hit.height; ++row) {
                        fill_n(mapcells.begin() + row * w + hit.x, hit.width,
                               pair<weak_ptr<Grid>, int>(live->grid, i));
                    }
                    bool outline = r.width > 3 && r.height > 3;
                    if (outline || c->cellcolor != p->cellcolor) {
                        mapdc.SetPen(outline ? line : *wxTRANSPARENT_PEN);
                        mapdc.SetBrush(wxBrush(LightColor(c->cellcolor)));
                        mapdc.DrawRectangle(r);
                    }
                    if (c->HasHeader()) {
                        auto label =
                            project({cx, cy + c->ycenteroff, c->txs, c->tys}, base, target);
                        mapdc.SetPen(*wxTRANSPARENT_PEN);
                        mapdc.SetBrush(ink);
                        mapdc.DrawRectangle(label.x + label.width / 8, label.y + label.height / 3,
                                            max(1, label.width * 3 / 4), max(1, label.height / 3));
                    }
                    if (c.get() == focus) {
                        mapview = project({cx, cy, c->minx, c->miny}, base, target);
                        self(self, view, view, 0, 0, view, mapview);
                    } else {
                        self(self, c.get(), live->grid->cells[i].get(), cx, cy, base, target);
                    }
                }
            };
            mapview = wxRect(0, 0, w, h);
            draw(draw, root, doc->root.get(), 0, 0, root, mapview);
            maplayout = doc->layouts;
        }
        auto pos = GetViewStart() - wxPoint(doc->centerx, doc->centery);
        auto scale = doc->currentviewscale;
        auto gutter = doc->hierarchysize;
        wxRect visible(wxRound(pos.x / scale) - gutter, wxRound(pos.y / scale) - gutter,
                       wxRound(size.x / scale), wxRound(size.y / scale));
        auto sel = doc->SelectRect(doc->selected);
        auto area = MapArea(sel);
        if (GetUpdateRegion().Contains(area) == wxOutRegion) { return; }
        maparea = area;
        neighbors.clear();
        sel.Offset(-gutter, -gutter);
        int gap = FromDIP(8), pad = 3 * gap / 2;
        auto blue = wxColour(28, 116, 220), orange = wxColour(232, 73, 16);
        dc.SetDeviceOrigin(area.x, area.y);
        dc.SetPen(wxPen(LightColor(0x988374)));
        dc.SetBrush(wxBrush(LightColor(0xfbf9f7)));
        dc.DrawRoundedRectangle(0, 0, area.width, area.height, gap);
        dc.SetDeviceOrigin(area.x + pad, area.y + pad);
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        dc.SetPen(wxPen(LightColor(0xd4c7bc)));
        dc.DrawRectangle(wxRect(minimap.GetSize()).Inflate(1));
        dc.DrawBitmap(minimap, 0, 0);
        visible.Intersect(wxRect(0, 0, view->sx, view->sy));
        if (!visible.IsEmpty()) {
            auto r = project(visible, view, mapview);
            r.Inflate(max(2, (FromDIP(18) + 1 - r.width) / 2),
                      max(2, (FromDIP(18) + 1 - r.height) / 2));
            doc->DrawShade(dc, r, wxColour(blue.Red(), blue.Green(), blue.Blue(), 32));
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.SetPen(wxPen(*wxWHITE, FromDIP(4)));
            dc.DrawRectangle(r);
            dc.SetPen(wxPen(blue, FromDIP(2)));
            dc.DrawRectangle(r);
        }
        auto &s = doc->selected;
        if (s.grid) {
            auto r = project(sel, view, mapview);
            if (max(r.width, r.height) >= FromDIP(12)) {
                r.Inflate(max(0, (gap + 1 - r.width) / 2), max(0, (gap + 1 - r.height) / 2));
                dc.SetPen(wxPen(*wxWHITE, FromDIP(4)));
                dc.DrawRectangle(r);
                dc.SetPen(wxPen(orange, FromDIP(2)));
                dc.DrawRectangle(r);
            } else {
                dc.SetPen(wxPen(*wxWHITE, FromDIP(2)));
                dc.SetBrush(wxBrush(orange));
                dc.DrawCircle(r.x + r.width / 2, r.y + r.height / 2, FromDIP(6));
            }
        }
        auto pointer = mapmouse - area.GetPosition() - wxPoint(pad, pad);
        if (wxRect(minimap.GetSize()).Contains(pointer) && MapCell(mapmouse).grid) {
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.SetPen(wxPen(*wxWHITE, FromDIP(4)));
            dc.DrawCircle(pointer, gap);
            dc.SetPen(wxPen(blue, FromDIP(2)));
            dc.DrawCircle(pointer, gap);
        }
        int top = minimap.GetHeight() + 3 * gap;
        if (area.height <= top) { return; }
        dc.SetDeviceOrigin(area.x, area.y + top);
        dc.SetPen(wxPen(LightColor(0xd4c7bc)));
        dc.DrawLine(gap, 0, area.width - gap, 0);
        if (s.grid && area.height > top + 3 * gap) {
            auto &g = *s.grid;
            auto &v = doc->vim;
            bool lead = v.Selecting() && !s.TextEdit() && v.x >= s.x && v.x < s.x + s.xs &&
                        v.y >= s.y && v.y < s.y + s.ys;
            int x = lead ? v.x : min(s.x, g.xs - 1), y = lead ? v.y : min(s.y, g.ys - 1);
            int cols = min(7, g.xs), rows = min(5, g.ys);
            int x0 = clamp(x - cols / 2, 0, g.xs - cols), y0 = clamp(y - rows / 2, 0, g.ys - rows);
            int dx = min(2 * gap, minimap.GetWidth() / cols), dy = min(2 * gap, 5 * gap / rows);
            int left = (area.width - cols * dx) / 2;
            int offset = (7 * gap - rows * dy) / 2;
            dc.SetPen(*wxTRANSPARENT_PEN);
            loop(j, rows) loop(i, cols) {
                auto &c = g.C(x0 + i, y0 + j);
                bool active = x0 + i == x && y0 + j == y;
                auto color = LightColor(c->HasContent() ? 0x978474 : 0xe2dad4);
                wxRect tile(left + i * dx, offset + j * dy, dx, dy);
                tile.Offset(area.x, area.y + top);
                neighbors.emplace_back(tile, wxPoint(x0 + i, y0 + j));
                dc.SetBrush(wxBrush(tile.Contains(mapmouse) ? blue : active ? orange : color));
                dc.DrawRectangle(left + i * dx, offset + j * dy, dx - 1, dy - 1);
            }
        }
        auto dest = MapCell(mapmouse);
        auto &preview = dest.grid ? dest : s;
        if (!preview.grid) { return; }
        auto text = wxString::Format("%d:%d", preview.y + 1, preview.x + 1);
        if (auto *c = preview.GetCell()) {
            auto &label = c->HasText() ? c->text.t : c->note;
            if (!label.empty()) { text << "   " << label.Left(120).BeforeFirst('\n'); }
        } else if (!preview.Thin()) {
            text << "   " << preview.xs << " × " << preview.ys;
        }
        dc.SetDeviceOrigin(area.x, area.GetBottom() + 1 - 3 * gap);
        dc.SetFont(GetFont());
        dc.SetTextForeground(LightColor(dest.grid ? 0x9c490c : 0x473329));
        dc.SetBackgroundMode(wxTRANSPARENT);
        wxRect rect(gap, 0, area.width - 2 * gap, 3 * gap);
        dc.DrawLabel(wxControl::Ellipsize(text, dc, wxELLIPSIZE_END, rect.width), rect,
                     wxALIGN_CENTER);
    }

    void OnPaint(wxPaintEvent &event) {
        wxAutoBufferedPaintDC dc(this);
        // Layout already supplies our bounds. Avoid measuring text again after drawing it.
        dc.DisableAutomaticBoundingBoxUpdates();
        doc->Draw(dc);
        if (showmap && doc->vim.hints.empty()) {
            DrawMap(dc);
        } else {
            maparea = {};
        }
        if (!doc->vim.hints.empty()) {
            dc.SetDeviceOrigin(0, 0);
            bool compact = doc->vim.hints.back().keys.size() > 2;
            dc.SetFont(wxFont(wxFontInfo(compact ? 7 : 9).Family(wxFONTFAMILY_TELETYPE).Bold()));
            dc.SetPen(wxPen(wxColour(81, 58, 14)));
            dc.SetBrush(wxBrush(wxColour(255, 224, 111)));
            dc.SetTextForeground(wxColour(37, 27, 7));
            dc.SetBackgroundMode(wxTRANSPARENT);
            auto typed = doc->vim.pending.Mid(1);
            auto glyph = dc.GetTextExtent("M");
            auto size = GetClientSize();
            wxRegion occupied;
            loopvrev(i, doc->vim.hints) {
                auto &hint = doc->vim.hints[i];
                wxString label;
                if (!hint.keys.StartsWith(typed, &label)) { continue; }
                int pad = compact ? 1 : 2;
                int w = glyph.x * label.size() + 2 * pad, h = glyph.y + 2;
                auto &r = hint.rect;
                int right = max(0, r.GetRight() - w), left = min(r.x + 1, size.x - w);
                int middle = clamp(r.y + (r.height - h) / 2, 0, max(0, size.y - h));
                wxRect badge(right, middle, w, h);
                if (occupied.Contains(badge) != wxOutRegion) {
                    for (int y : {middle, r.y, r.GetBottom() - h}) {
                        badge.y = clamp(y, 0, max(0, size.y - h));
                        badge.x = left;
                        if (occupied.Contains(badge) == wxOutRegion) { break; }
                        badge.x = right;
                        if (occupied.Contains(badge) == wxOutRegion) { break; }
                    }
                }
                occupied.Union(badge);
                dc.DrawRoundedRectangle(badge, 2);
                dc.DrawText(label, badge.x + pad, badge.y + 1);
            }
        }
        // Don't touch other widgets such as the status bar from here: on GTK their update
        // redraws them synchronously from within this draw handler and crashes in cairo.
    };

    void OnMotion(wxMouseEvent &me) {
        if (mapdrag || (!pressedoncanvas && !me.MiddleIsDown())) {
            MapHover(me.GetPosition());
            if (mapdrag || maparea.Contains(me.GetPosition()) || me.LeftIsDown()) { return; }
        }
        auto beyondedge = DragsBeyondEdge(me);
        wxInfoDC dc(this);
        if (!beyondedge) { doc->UpdateHover(dc, me.GetX(), me.GetY()); }
        if (me.LeftIsDown() || me.RightIsDown()) {
            AltWithMouse(me);
            if (me.AltDown() && me.ShiftDown()) {
                doc->Copy(A_DRAGANDDROP);
                Refresh();
            } else if (beyondedge) {
                StartAutoScroll();
            } else {
                DragToHover();
            }
        } else if (me.MiddleIsDown()) {
            wxPoint p = me.GetPosition() - lastmousepos;
            CursorScroll(-p.x, -p.y);
        } else {
            pressedoncanvas = false;
            doc->EndFoldPeek();  // Released outside of the canvas.
            if (doc->hover != doc->prev && !doc->hover.Thin()) {
                sys->frame->UpdateStatus(doc->hover, false);
            }
        }
        lastmousepos = me.GetPosition();
    }

    // Extends the dragged selection, or moves the target of a ctrl/alt drag, to the hovered
    // cell.
    void DragToHover() {
        if (doc->isctrlshiftdrag != 0) {
            doc->begindrag = doc->hover;
        } else if (!doc->hover.Thin()) {
            auto before = doc->BeforeSelect();
            if (doc->begindrag.Thin() || doc->selected.Thin()) {
                doc->SetSelect(doc->hover);
                doc->ResetCursor();
                doc->RefreshSelect(before);
            } else {
                Selection old = doc->selected;
                doc->selected.Merge(doc->begindrag, doc->hover);
                if (!(old == doc->selected)) {
                    doc->ResetCursor();
                    doc->RefreshSelect(before);
                }
            }
        }
        doc->vim.External();
        sys->frame->UpdateStatus(doc->selected, true);
    }

    // Dragging beyond this rectangle scrolls. It leaves out a strip along the edges of the
    // canvas, since a maximized window leaves no room beyond them, and overlay scrollbars
    // cover them.
    wxRect AutoScrollFreeRect() const { return GetClientRect().Deflate(8); }

    // Beyond the edge, OnAutoScroll() hovers and drags to the cell nearest to the pointer
    // instead. Hovering what's under the pointer as well would flip the hover shadow between
    // the two on every motion event, repainting large parts of the canvas.
    bool DragsBeyondEdge(const wxMouseEvent &me) const {
        return pressedoncanvas && (me.LeftIsDown() || me.RightIsDown()) &&
               !(me.AltDown() && me.ShiftDown()) &&
               !AutoScrollFreeRect().Contains(me.GetPosition());
    }

    void StartAutoScroll() {
        if (!autoscrolltimer.IsRunning()) { autoscrolltimer.Start(30); }
    }

    // Scrolls by how far the pointer is beyond AutoScrollFreeRect(), and drags the selection
    // to the cell nearest to it in that rectangle.
    void OnAutoScroll(wxTimerEvent &) {
        auto state = wxGetMouseState();
        auto p = ScreenToClient(state.GetPosition());
        auto r = AutoScrollFreeRect();
        auto dx = p.x < r.GetLeft() ? p.x - r.GetLeft() : max(0, p.x - r.GetRight());
        auto dy = p.y < r.GetTop() ? p.y - r.GetTop() : max(0, p.y - r.GetBottom());
        if (!(state.LeftIsDown() || state.RightIsDown())) { pressedoncanvas = false; }
        if (!pressedoncanvas || (dx == 0 && dy == 0)) {
            if (!GetClientRect().Contains(p)) { doc->SetHoverShade(wxRect()); }
            autoscrolltimer.Stop();
            return;
        }
        // Start at a speed of its own, the pointer can't get far beyond a canvas at the edge of
        // the screen, and speed up with the distance from there.
        auto speed = [](int d) { return d == 0 ? 0 : d + (d > 0 ? 8 : -8); };
        doc->ScrollBy(speed(dx), speed(dy));
        // Once scrolled to the end, the edge of the canvas shows the margin around the cells.
        // Stay clear of that, and of the cells' edges, where a thin selection would be hovered.
        auto *root = doc->currentdrawroot;
        if (root != nullptr && root->grid && doc->currentviewscale == 1.0) {
            auto &grid = root->grid;
            wxRect cells = grid->GetRect(doc.get(), Selection(grid, 0, 0, grid->xs, grid->ys));
            cells.Deflate(grid->cell_margin + g_selmargin + 1);
            CalcScrolledPosition(cells.x, cells.y, &cells.x, &cells.y);
            cells.Offset(doc->centerx, doc->centery);
            if (cells.Intersects(r)) { r.Intersect(cells); }
        }
        wxInfoDC dc(this);
        doc->UpdateHover(dc, std::clamp(p.x, r.GetLeft(), r.GetRight()),
                         std::clamp(p.y, r.GetTop(), r.GetBottom()));
        DragToHover();
    }

    void SelectClick(int mx, int my, bool right, int isctrlshift, bool recursive = false) {
        wxInfoDC dc(this);
        if (mx < 0 || my < 0) {
            return;  // for some reason, using just the "menu" key sends a right-click at (-1, -1)
        }
        doc->isctrlshiftdrag = isctrlshift;
        doc->UpdateHover(dc, mx, my);
        auto before = doc->BeforeSelect();
        doc->SelectClick(right, recursive);
        doc->vim.External();
        sys->frame->UpdateStatus(doc->selected, true);
        doc->RefreshSelect(before);
    }

    void OnLeftDown(wxMouseEvent &me) {
        if (maparea.Contains(me.GetPosition())) {
            SetFocus();
            pressedoncanvas = false;
            mapdrag = true;
            CaptureMouse();
            MapHover(me.GetPosition());
            return;
        }
        AltWithMouse(me);
#ifndef __WXMSW__
        // seems to not want to give the canvas focus otherwise (thinks its already in focus
        // when its not?)
        if (frame->filter != nullptr) { frame->filter->SetFocus(); }
#endif
        SetFocus();
        pressedoncanvas = true;
        if (me.ShiftDown()) {
            {
                // Before the selection gets extended.
                wxInfoDC dc(this);
                doc->UpdateHover(dc, me.GetX(), me.GetY());
                doc->KeepFoldSel(me.CmdDown());
            }
            // Shift+click on a fold icon unfolds recursively instead.
            if (doc->hoverfoldicon.IsEmpty() || me.CmdDown() || me.AltDown()) {
                OnMotion(me);
                return;
            }
        }
        SelectClick(me.GetX(), me.GetY(), false,
                    static_cast<int>(me.CmdDown()) + static_cast<int>(me.AltDown()) * 2,
                    me.ShiftDown());
    }

    void OnLeftUp(wxMouseEvent &me) {
        if (std::exchange(mapdrag, false)) {
            ReleaseMouse();
            auto dest = MapCell(me.GetPosition());
            MapHover({-1, -1});
            if (!dest.grid) { return; }
            auto &vim = doc->vim;
            auto &s = doc->selected;
            bool extend = me.ShiftDown() && s.grid == dest.grid && !s.Thin();
            if (!extend && (!dest.EqLoc(s) || s.TextEdit())) { vim.Remember(vim.Here()); }
            vim.Finish();
            vim.message.clear();
            if (extend) {
                Selection anchor(s.grid, vim.Selecting() ? vim.ax : s.x,
                                 vim.Selecting() ? vim.ay : s.y, 1, 1);
                doc->begindrag = anchor;
                s.Merge(anchor, dest);
            } else {
                doc->SetSelect(dest);
            }
            vim.External();
            if (doc->MultiSel()) { doc->multiselanchor = s; }
            doc->ScrollOrZoom(true);
            frame->UpdateStatus(doc->selected, true);
            ShowTrail();
            return;
        }
        AltWithMouse(me);
        pressedoncanvas = false;
        doc->knobdrag = false;
        doc->EndFoldPeek(true);
        if (me.CmdDown() || me.AltDown()) {
            wxInfoDC dc(this);
            doc->UpdateHover(dc, me.GetX(), me.GetY());
            doc->SelectUp();
            doc->vim.External();
            sys->frame->UpdateStatus(doc->selected, true);
            Refresh();
        }
    }

    void OnRightDown(wxMouseEvent &me) {
        if (mapdrag || maparea.Contains(me.GetPosition())) { return; }
        AltWithMouse(me);
        SetFocus();
        pressedoncanvas = true;
        SelectClick(me.GetX(), me.GetY(), true, 0);
        lastrmbwaswithctrl = me.CmdDown();
#ifndef __WXMSW__
        me.Skip();  // otherwise EVT_CONTEXT_MENU won't be triggered?
#endif
    }

    void OnLeftDoubleClick(wxMouseEvent &me) {
        if (maparea.Contains(me.GetPosition())) { return OnLeftDown(me); }
        wxInfoDC dc(this);
        doc->UpdateHover(dc, me.GetX(), me.GetY());
        doc->DoubleClick(me.CmdDown(), me.ShiftDown());
        doc->vim.External();
        sys->frame->UpdateStatus(doc->selected, true);
        Refresh();
    }

    void ShowTrail() {
        auto &vim = doc->vim;
        auto msg = vim.message;
        if (msg.empty() && (!vim.pending.empty() || vim.insertingreg)) { msg = vim.Hint(); }
        if (msg.empty() && vim.Selecting() && !doc->selected.TextEdit()) {
            msg << doc->selected.xs << " × " << doc->selected.ys;
        }
        if (msg.empty() && doc->selected.grid) {
            auto *p = doc->selected.grid->cell;
            for (; p && p->parent && msg.size() < 100; p = p->parent) {
                if (!p->HasText()) { continue; }
                if (!msg.empty()) { msg.Prepend(" / "); }
                msg.Prepend(p->text.t.Left(48));
            }
        }
        if (frame->GetStatusBar()->GetStatusText(0) != msg) { frame->SetStatusText(msg); }
    }

    bool choosing {false};

    void EditKey(int k) {
        auto &vim = doc->vim;
        if (k == '\t' && (vim.insertingreg || vim.prefix == '"')) {
            choosing = true;
            {
                VimPicker picker(frame, _("Registers"), {}, 0);
                picker.items = VimPicker::Registers(vim);
                k = picker.Choose();
            }
            SetFocus();
            choosing = false;
            if (k < 0 && !vim.prompt.empty()) {
                vim.insertingreg = false;
                return frame->ShowMode(doc.get());
            }
            if (k < 0) { k = 27; }
        }
        vim.Key(k);
        if (std::exchange(doc->vim.quit, false)) {
            doc->Action(wxID_CLOSE);
            return;
        }
        if (frame->GetCurrentTab() == this) {
            if (vim.prompt.empty()) { ShowTrail(); }
            frame->ShowMode(doc.get());
            frame->UpdateAmountStatus(doc->selected);
            if (auto id = std::exchange(vim.picker, 0)) {
                frame->Browse(id, std::exchange(vim.query, {}));
            }
        }
    }

    void UseRegister(int id, bool before) {
        auto &vim = doc->vim;
        if (vim.insertingreg || vim.prefix == '"') {
            EditKey(id);
        } else if (vim.Typing() || !vim.prompt.empty()) {
            EditKey(18);
            EditKey(id);
        } else {
            if (vim.op || vim.prefix || !vim.hints.empty()) { EditKey(27); }
            EditKey('"');
            EditKey(id);
            EditKey(before ? 'P' : 'p');
        }
    }

    void OnHook(wxKeyEvent &ke) {
        int k = ke.GetKeyCode();
        if (mapdrag) {
            ke.Skip();
            return;
        }
        MapHover({-1, -1});
        if (!doc->vim.hints.empty() && (ke.ControlDown() || ke.AltDown())) { return EditKey(27); }
        if ((ke.GetModifiers() == wxMOD_ALT || ke.GetModifiers() == (wxMOD_ALT | wxMOD_SHIFT)) &&
            (k == 'H' || k == 'J' || k == 'K' || k == 'L') && !doc->vim.Typing() &&
            doc->vim.prompt.empty()) {
            return EditKey(-(ke.ShiftDown() ? k : k + 'a' - 'A'));
        }
        if (ke.GetModifiers() == wxMOD_CONTROL) {
            if (k == '[') { return EditKey(27); }
            if (!doc->vim.prompt.empty()) {
                if (k == 'C') { return EditKey(27); }
                if (k == 'V' || k == 'R') { return EditKey(k - '@'); }
                if (k == 'P' || k == 'N') { return EditKey(k == 'P' ? Vim::Up : Vim::Down); }
                if (k == 'B' || k == 'E') { return EditKey(k == 'B' ? Vim::Home : Vim::End); }
                if (k == 'W' || k == 'U') { return EditKey(k - '@'); }
                return;
            }
            if (!doc->vim.Typing() && k == 'I') { return EditKey(Vim::Forward); }
            if (doc->vim.Selecting() && !doc->selected.TextEdit() && k == 'Z') {
                return EditKey(26);
            }
            if (k == 'U' || k == 'R' ||
                (doc->vim.Typing() ? k == 'W' || k == 'C'
                                   : k == 'D' || k == 'V' || k == 'O' || k == 'L' || k == 'B' ||
                                         k == 'F' || k == 'A' || k == 'X')) {
                return EditKey(k - '@');
            }
        } else if (ke.GetModifiers() == wxMOD_SHIFT && k == WXK_TAB) {
            return EditKey(Vim::BackTab);
        } else if (ke.GetModifiers() == wxMOD_SHIFT && k == WXK_RETURN) {
            return EditKey(Vim::Child);
        } else if (!ke.HasAnyModifiers()) {
            switch (k) {
                case WXK_ESCAPE: return EditKey(27);
                case WXK_NUMPAD_ENTER:
                case WXK_RETURN: return EditKey('\r');
                case WXK_TAB: return EditKey('\t');
                case WXK_BACK: return EditKey(8);
                case WXK_DELETE: return EditKey(127);
                case WXK_LEFT: return EditKey(Vim::Left);
                case WXK_RIGHT: return EditKey(Vim::Right);
                case WXK_UP: return EditKey(Vim::Up);
                case WXK_DOWN: return EditKey(Vim::Down);
                case WXK_HOME: return EditKey(Vim::Home);
                case WXK_END: return EditKey(Vim::End);
            }
        }
        ke.Skip();
    }

    void OnKeyDown(wxKeyEvent &ke) {
        // Mouse capture can bypass the character hook.
        if (mapdrag) {
            if (ke.GetKeyCode() == WXK_ESCAPE) {
                mapdrag = false;
                ReleaseMouse();
                MapHover({-1, -1});
            }
            return;
        }
#ifdef __WXGTK__
        // Char events can't tell CTRL+TAB from CTRL+I (see Document::Key()), and letting GTK
        // have it moves the focus away from the canvas.
        if (ke.GetKeyCode() == WXK_TAB && ke.GetModifiers() & wxMOD_CONTROL) {
            sys->frame->SetStatus(doc->Action(ke.ShiftDown() ? A_PREVFILE : A_NEXTFILE));
            return;
        }
#endif
        // Ctrl over a link shows that a click follows it.
        if (ke.GetKeyCode() == WXK_CONTROL) { doc->HoverUnderPointer(false); }
#ifdef __WXMAC__
        if (wxAcceleratorEntry entry; FindAcceleratorForKey(ke, entry, nullptr)) {
            wxCommandEvent ce(wxEVT_MENU, entry.GetCommand());
            frame->GetEventHandler()->ProcessEvent(ce);
            return;
        }
#endif
        ke.Skip();
    }
    // Text size / column width changes made with Shift/Alt+wheel skip relayouting until the
    // modifier is released.
    void OnKeyUp(wxKeyEvent &ke) {
        int code = ke.GetKeyCode();
        if (code == WXK_SHIFT || code == WXK_ALT) { doc->FlushPendingLayout(); }
        if (code == WXK_CONTROL) { doc->HoverUnderPointer(false); }
        ke.Skip();
    }
    void OnKillFocus(wxFocusEvent &fe) {
        if (doc) {
            doc->FlushPendingLayout();
            doc->EndFoldPeek();
            if (!choosing && !doc->vim.prompt.empty()) { doc->vim.Prompt(27); }
            if (!choosing && !doc->vim.pending.empty()) {
                doc->vim.Reset();
                doc->vim.sequence.clear();
            }
        }
        fe.Skip();
    }
    void OnChar(wxKeyEvent &ce) {
#ifndef __WXMAC__
        // Without this check, Alt+[Alphanumericals], Alt+Shift+[Alphanumericals] and
        // Alt+[Shift]+cursor (scrolling) don't work. The 128 makes sure unicode entry on e.g.
        // Polish keyboards still works. (on Linux in particular).
        if ((ce.GetModifiers() == wxMOD_ALT || ce.GetModifiers() == (wxMOD_ALT | wxMOD_SHIFT)) &&
            (ce.GetUnicodeKey() < 128)) {
            ce.Skip();
            return;
        }
#endif

        if (ce.GetUnicodeKey() >= ' ' && (!ce.CmdDown() || ce.AltDown())) {
            return EditKey(ce.GetUnicodeKey());
        }
        bool unprocessed = false;
        sys->frame->SetStatus(doc->Key(ce.GetUnicodeKey(), ce.GetKeyCode(), ce.AltDown(),
                                       ce.CmdDown(), ce.ShiftDown(), unprocessed));
        // Typing moves or collapses the text selection.
        sys->frame->UpdateAmountStatus(doc->selected);
        if (unprocessed) {
            ce.Skip();
        } else {
            doc->vim.External();
        }
    }

    // Keeps releasing Alt after using it with the mouse from opening the menu bar, see
    // TSFrame::altwithmouse.
    void AltWithMouse(const wxMouseEvent &me) {
#ifdef __WXMSW__
        if (me.AltDown()) { frame->altwithmouse = true; }
#endif
    }

    void OnMouseWheel(wxMouseEvent &me) {
        if (mapdrag || maparea.Contains(me.GetPosition())) { return; }
        if (!doc->vim.hints.empty()) { EditKey(27); }
        AltWithMouse(me);
        bool ctrl = me.CmdDown();
        bool fontsize = ctrl && me.ShiftDown() && me.AltDown();
        if (sys->zoomscroll) { ctrl = !ctrl; }
        if (me.AltDown() || ctrl || me.ShiftDown()) {
            mousewheelaccum += me.GetWheelRotation();
            int steps = mousewheelaccum / me.GetWheelDelta();
            if (steps == 0) { return; }
            mousewheelaccum -= steps * me.GetWheelDelta();
            if (fontsize) {
                loop(i, abs(steps)) doc->Action(steps > 0 ? A_INCFONTSIZE : A_DECFONTSIZE);
                return;
            }
            bool deferlayout = me.AltDown() || me.ShiftDown();
            // CTRL+ALT+wheel and CTRL+SHIFT+wheel leave sub-grids alone, like CTRL+ALT+PGUP/PGDN
            // and CTRL+SHIFT+PGUP/PGDN.
            sys->frame->SetStatus(
                doc->Wheel(steps, me.AltDown(), ctrl, me.ShiftDown(), !me.CmdDown(), deferlayout));
        } else if (me.GetWheelAxis() != 0U) {
            CursorScroll(me.GetWheelRotation() * g_scrollratewheel, 0);
        } else {
            CursorScroll(0, -me.GetWheelRotation() * g_scrollratewheel);
        }
    }

    void OnZoomGesture(wxZoomGestureEvent &ge) {
        // A pinch maps to the same hierarchical zoom as Ctrl+mousewheel and the
        // Zoom In / Zoom Out menu items. wxZoomGestureEvent reports a cumulative
        // factor that is 1.0 when the gesture starts, grows as the fingers spread
        // (zoom in) and shrinks as they pinch together (zoom out). We turn that
        // continuous factor into discrete zoom steps each time it crosses a fixed
        // ratio threshold, similar to how mousewheelaccum batches wheel events.
        if (ge.IsGestureStart()) { zoomgesturebase = 1.0; }
        double factor = ge.GetZoomFactor();
        if (factor <= 0.0) { return; }
        const double stepfactor = 1.4;  // pinch ratio required per zoom step
        int steps = 0;
        while (factor / zoomgesturebase >= stepfactor) {
            steps++;
            zoomgesturebase *= stepfactor;
        }
        while (zoomgesturebase / factor >= stepfactor) {
            steps--;
            zoomgesturebase /= stepfactor;
        }
        // Zoom at the fingers: on a touch screen, they don't move the mouse pointer.
        if (steps != 0) {
            sys->frame->SetStatus(
                doc->Wheel(steps, false, true, false, true, false, ge.GetPosition()));
        }
    }

    void OnSize(wxSizeEvent &se) {
        maplayout = -1;
        if (!doc->vim.hints.empty()) { doc->vim.Reset(); }
        doc->ResetAnchor();
        doc->UpdateLayout();
        Refresh();
        se.Skip();
    }
    void OnContextMenuClick(wxContextMenuEvent &cme) {
        if (maparea.Contains(ScreenToClient(cme.GetPosition()))) { return; }
        if (lastrmbwaswithctrl) {
            auto tagmenu = make_unique<wxMenu>();
            doc->RecreateTagMenu(*tagmenu);
            PopupMenu(tagmenu.get());
        } else {
            PopupMenu(frame->editmenupopup);
        }
    }

    // The cells move under a pointer that stays put, so hover what's under it now.
    void CursorScroll(int dx, int dy) {
        if (!doc->vim.hints.empty()) { EditKey(27); }
        doc->ScrollBy(dx, dy);
        doc->HoverUnderPointer();
    }
};
