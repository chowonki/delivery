// 탁송체크 화면
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using System.Windows.Forms;

namespace DeliveryCheck
{
    // ── 열기 암호 입력 ──
    sealed class PasswordDialog : Form
    {
        readonly TextBox box;
        public string Password => box.Text;

        public PasswordDialog(string fileName, bool retry)
        {
            Text = "엑셀 암호";
            Font = new Font("맑은 고딕", 9.75f);
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = ShowInTaskbar = ShowIcon = false;
            StartPosition = FormStartPosition.CenterParent;
            AutoScaleMode = AutoScaleMode.Dpi;
            ClientSize = new Size(420, 150);
            var label = new Label
            {
                Text = (retry ? "암호가 맞지 않아요. 다시 입력해 주세요.\r\n" : "") + fileName + "\r\n열기 암호를 입력해 주세요. (저장하지 않아요)",
                Location = new Point(14, 12), Size = new Size(392, 54),
                ForeColor = retry ? Color.Firebrick : SystemColors.ControlText,
            };
            box = new TextBox { UseSystemPasswordChar = true, Location = new Point(14, 70), Width = 392 };
            var ok = new Button { Text = "열기", DialogResult = DialogResult.OK, Location = new Point(232, 108), Width = 84 };
            var cancel = new Button { Text = "건너뛰기", DialogResult = DialogResult.Cancel, Location = new Point(322, 108), Width = 84 };
            AcceptButton = ok; CancelButton = cancel;
            Controls.AddRange(new Control[] { label, box, ok, cancel });
        }
    }

    // ── 중첩 일정·비용 고르기 ──
    sealed class ChoiceDialog : Form
    {
        readonly ListBox list;
        readonly List<Candidate> items;
        public int ChosenId => list.SelectedIndex >= 0 ? items[list.SelectedIndex].Id : -1;

        public ChoiceDialog(string title, string plate, List<Candidate> candidates, bool fee)
        {
            items = candidates;
            Text = title;
            Font = new Font("맑은 고딕", 9.75f);
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = ShowInTaskbar = ShowIcon = false;
            StartPosition = FormStartPosition.CenterParent;
            AutoScaleMode = AutoScaleMode.Dpi;
            ClientSize = new Size(640, 300);
            var label = new Label
            {
                Text = plate + " — 맞는 기록을 골라 주세요. 일정을 고르면 같은 기록의 탁송비용·상태도 함께 바뀌어요.",
                Location = new Point(12, 10), Size = new Size(616, 22),
            };
            list = new ListBox { Location = new Point(12, 36), Size = new Size(616, 210), IntegralHeight = false };
            foreach (var c in candidates)
                list.Items.Add($"{(fee ? c.Number.ToString("N0") + "원" : c.Text)}    ·  {Rules.VendorName(c.Vendor)}  ·  {c.State}  ·  {c.Source}");
            if (list.Items.Count > 0) list.SelectedIndex = 0;
            list.DoubleClick += (s, e) => { if (list.SelectedIndex >= 0) { DialogResult = DialogResult.OK; Close(); } };
            var ok = new Button { Text = "고르기", DialogResult = DialogResult.OK, Location = new Point(452, 258), Width = 84 };
            var cancel = new Button { Text = "취소", DialogResult = DialogResult.Cancel, Location = new Point(544, 258), Width = 84 };
            AcceptButton = ok; CancelButton = cancel;
            Controls.AddRange(new Control[] { label, list, ok, cancel });
        }
    }

    // ── 열 필터: 값을 골라서 걸러 보기 (엑셀의 필터처럼) ──
    sealed class FilterDialog : Form
    {
        const string AllItem = "(모두 선택)";
        readonly TextBox search;
        readonly CheckedListBox list;
        readonly Button ok;
        readonly List<string> values;
        readonly Dictionary<string, bool> on = new Dictionary<string, bool>();
        List<string> shown = new List<string>();
        bool syncing;

        // 확인을 눌렀을 때 고른 값들
        public HashSet<string> Chosen { get; private set; }

        // current가 null이면 아직 거르지 않은 열이에요 (모두 체크).
        public FilterDialog(string column, List<string> values, HashSet<string> current)
        {
            this.values = values;
            foreach (string v in values) on[v] = current == null || current.Contains(v);
            Text = column + " 필터";
            Font = new Font("맑은 고딕", 9.75f);
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = ShowInTaskbar = ShowIcon = false;
            StartPosition = FormStartPosition.Manual;
            AutoScaleMode = AutoScaleMode.Dpi;
            ClientSize = new Size(300, 372);
            var label = new Label { Text = "보려는 값만 체크해 주세요.", Location = new Point(12, 10), Size = new Size(276, 20) };
            search = new TextBox { Location = new Point(12, 34), Width = 276 };
            list = new CheckedListBox { Location = new Point(12, 66), Size = new Size(276, 256), IntegralHeight = false, CheckOnClick = true, HorizontalScrollbar = true };
            ok = new Button { Text = "확인", DialogResult = DialogResult.OK, Location = new Point(12, 334), Width = 84 };
            var clear = new Button { Text = "필터 지우기", DialogResult = DialogResult.Abort, Location = new Point(102, 334), Width = 100, Enabled = current != null };
            var cancel = new Button { Text = "취소", DialogResult = DialogResult.Cancel, Location = new Point(208, 334), Width = 80 };
            AcceptButton = ok; CancelButton = cancel;
            Controls.AddRange(new Control[] { label, search, list, ok, clear, cancel });
            search.TextChanged += (s, e) => Fill();
            list.ItemCheck += OnItemCheck;
            FormClosing += (s, e) =>
            {
                if (DialogResult != DialogResult.OK) return;
                // 검색해서 골랐으면 보이는 값 중 체크한 것만 남겨요.
                Chosen = new HashSet<string>((search.Text.Trim().Length > 0 ? shown : values).Where(v => on[v]));
            };
            Fill();
        }

        void Fill()
        {
            string q = search.Text.Trim();
            shown = values.Where(v => q.Length == 0 || v.IndexOf(q, StringComparison.CurrentCultureIgnoreCase) >= 0).ToList();
            syncing = true;
            try
            {
                list.BeginUpdate();
                list.Items.Clear();
                if (shown.Count > 0) list.Items.Add(AllItem, AllState());
                foreach (string v in shown) list.Items.Add(v, on[v]);
                list.EndUpdate();
            }
            finally { syncing = false; }
            ok.Enabled = shown.Any(v => on[v]);
        }

        CheckState AllState()
        {
            int n = shown.Count(v => on[v]);
            return n == 0 ? CheckState.Unchecked : n == shown.Count ? CheckState.Checked : CheckState.Indeterminate;
        }

        void OnItemCheck(object sender, ItemCheckEventArgs e)
        {
            if (syncing) return;
            syncing = true;
            try
            {
                if (e.Index == 0)   // (모두 선택): 보이는 값을 한꺼번에
                {
                    bool value = e.CurrentValue != CheckState.Checked;
                    e.NewValue = value ? CheckState.Checked : CheckState.Unchecked;
                    for (int i = 0; i < shown.Count; i++)
                    {
                        on[shown[i]] = value;
                        list.SetItemChecked(i + 1, value);
                    }
                }
                else
                {
                    on[shown[e.Index - 1]] = e.NewValue == CheckState.Checked;
                    list.SetItemCheckState(0, AllState());
                }
            }
            finally { syncing = false; }
            ok.Enabled = shown.Any(v => on[v]);
        }
    }

    // ── 결과 표: Ctrl+C로 복사하는 동안을 알려 줘요 (금액 칸을 쉼표 없이 내보내려고) ──
    sealed class ResultGrid : DataGridView
    {
        public bool Copying { get; private set; }

        // 머리글 오른쪽 끝의 ▾ (열 필터) 단추
        public Func<int, bool> Filterable;
        public event Action<int> FilterRequested;
        public int FilterButtonWidth => Math.Max(16, 18 * DeviceDpi / 96);

        protected override void OnColumnHeaderMouseClick(DataGridViewCellMouseEventArgs e)
        {
            int column = e.ColumnIndex;
            bool onButton = e.Button == MouseButtons.Left && column >= 0 && Columns[column].Width >= FilterButtonWidth + 4
                && e.X >= Columns[column].Width - FilterButtonWidth;
            if (column >= 0 && Filterable != null && Filterable(column) && (onButton || e.Button == MouseButtons.Right))
            {
                // 정렬하지 않고 필터 창을 열어요 (마우스 처리가 끝난 뒤에).
                BeginInvoke(new Action(() => FilterRequested?.Invoke(column)));
                return;
            }
            base.OnColumnHeaderMouseClick(e);
        }

        public override DataObject GetClipboardContent()
        {
            Copying = true;
            try { return base.GetClipboardContent(); }
            finally { Copying = false; }
        }
    }

    // ── 메인 화면 ──
    sealed class MainForm : Form
    {
        internal const int CPick = GridText.Pick, CDone = GridText.Done, CSchedule = GridText.Schedule, CPlate = GridText.Plate,
            CAmount = GridText.Amount, CFee = GridText.Fee, CVat = GridText.Vat, CStatus = GridText.Status;
        const int MaxFileBytes = 40 * 1024 * 1024;

        static readonly string[] FilterKeys = { "all", "confirmed", "progress", "jeju", "carrier", "slack", "slack-replies", "review" };
        static readonly string[] FilterNames = { "전체", "금액 확인", "진행 중", "제주 출발", "캐리어탁송", "렌톡 문의 (캐리어·제주 제외)", "슬랙 답변", "확인 필요" };

        RichTextBox vehiclesBox, slackBox;
        Label vehiclesInfo;
        ListView fileList;
        ResultGrid grid;
        readonly List<RadioButton> filterButtons = new List<RadioButton>();
        TextBox searchBox;
        ToolStripStatusLabel status, totals;
        Button undoButton, clearFiltersButton;

        readonly List<VendorFile> files = new List<VendorFile>();
        List<Result> results;
        ParsedInput parsed;
        string filter = "all";
        // 열 필터: 열 번호 → 보여 줄 값들
        readonly Dictionary<int, HashSet<string>> columnFilters = new Dictionary<int, HashSet<string>>();
        bool rendering, bulkChecks;
        string lastPassword;   // 실행 중에만 기억해요 (파일·설정에 남기지 않아요)

        // 체크 칸 끌어서 여러 줄 체크
        DataGridViewCell checkDragStart;
        int checkDragRow;
        bool checkDragValue, checkDragging, recordingChecks;
        // 되돌리기: 마지막 체크 끌기 또는 슬랙 답변 반영
        readonly Dictionary<DataGridViewCell, bool> oldChecks = new Dictionary<DataGridViewCell, bool>();
        Dictionary<Result, Result> oldReplies = new Dictionary<Result, Result>();

        public MainForm()
        {
            Text = "탁송체크";
            Font = new Font("맑은 고딕", 9.75f);
            AutoScaleMode = AutoScaleMode.Dpi;
            ClientSize = new Size(1280, 800);
            MinimumSize = new Size(980, 620);
            StartPosition = FormStartPosition.CenterScreen;
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { }
            AllowDrop = true;
            DragEnter += OnDragEnter;
            DragDrop += OnDragDrop;
            BuildUi();
            UpdateVehicleInfo();
            RenderFilters();
            SetStatus("차량목록을 붙여넣고 업체 파일을 첨부한 뒤 [차량 조회]를 눌러요.");
            FormClosing += OnFormClosing;
        }

        void OnFormClosing(object sender, FormClosingEventArgs e)
        {
            if (results == null || !results.Any(r => r.Done || r.SlackReviewed || r.Copied)) return;
            if (MessageBox.Show(this, "완료 표시·복사 표시·슬랙 답변 반영 내용은 닫으면 사라져요. 닫을까요?", Text,
                    MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes)
                e.Cancel = true;
        }

        // ───────────── 화면 구성 ─────────────
        static Button MakeButton(string text, EventHandler click)
        {
            var b = new Button { Text = text, AutoSize = true, Padding = new Padding(6, 2, 6, 2), Margin = new Padding(0, 0, 6, 6) };
            b.Click += click;
            return b;
        }

        static GroupBox Group(string title) =>
            new GroupBox { Text = title, Dock = DockStyle.Fill, Padding = new Padding(8, 6, 8, 8), Margin = new Padding(0, 0, 8, 0) };

        static RichTextBox PlainBox() =>
            new RichTextBox { ScrollBars = RichTextBoxScrollBars.Vertical, DetectUrls = false, MaxLength = 32767, Dock = DockStyle.Fill };

        void BuildUi()
        {
            // ① ② ③ 입력 영역
            var top = new TableLayoutPanel { Dock = DockStyle.Top, Height = 230, Padding = new Padding(10, 8, 10, 4), ColumnCount = 3, RowCount = 1 };
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 32));
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 52));
            top.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 16));

            var g1 = Group("① 차량목록 — 한 줄에 한 대 (날짜·시간 붙은 줄도 돼요)");
            vehiclesBox = PlainBox();
            vehiclesBox.TextChanged += (s, e) =>
            {
                UpdateVehicleInfo();
                ClearResults("차량목록이 바뀌어서 결과를 지웠어요. 다시 조회해 주세요.");
            };
            vehiclesInfo = new Label { Dock = DockStyle.Bottom, Height = 22, TextAlign = ContentAlignment.MiddleLeft };
            g1.Controls.Add(vehiclesBox); g1.Controls.Add(vehiclesInfo);

            var g2 = Group("② 업체 파일 — 한빛탁송·오픈마일·렌톡 .xlsx (끌어다 놓아도 돼요)");
            fileList = new ListView { View = View.Details, FullRowSelect = true, GridLines = true, HideSelection = false, Dock = DockStyle.Fill, AllowDrop = true, ShowItemToolTips = true };
            fileList.Columns.Add("파일", 230); fileList.Columns.Add("업체", 110); fileList.Columns.Add("시트", 110);
            fileList.Columns.Add("기록", 60, HorizontalAlignment.Right); fileList.Columns.Add("확인할 점", 260);
            fileList.DragEnter += OnDragEnter;
            fileList.DragDrop += OnDragDrop;
            fileList.KeyDown += (s, e) => { if (e.KeyCode == Keys.Delete) OnRemoveFiles(s, e); };
            var fileButtons = new FlowLayoutPanel { Dock = DockStyle.Bottom, Height = 38, Padding = new Padding(0, 6, 0, 0) };
            fileButtons.Controls.Add(MakeButton("파일 추가…", OnAddFiles));
            fileButtons.Controls.Add(MakeButton("선택 빼기", OnRemoveFiles));
            g2.Controls.Add(fileList); g2.Controls.Add(fileButtons);

            var actions = new FlowLayoutPanel { Dock = DockStyle.Fill, FlowDirection = FlowDirection.TopDown, Padding = new Padding(0, 14, 0, 0) };
            var run = MakeButton("③ 차량 조회", OnRun);
            run.Font = new Font(Font.FontFamily, 12f, FontStyle.Bold);
            run.AutoSize = false; run.Size = new Size(170, 56);
            var reset = MakeButton("전체 초기화", OnReset);
            reset.AutoSize = false; reset.Size = new Size(170, 34);
            undoButton = MakeButton("작업 되돌리기", OnUndo);
            undoButton.Enabled = false;
            actions.Controls.AddRange(new Control[] { run, reset, undoButton });

            top.Controls.Add(g1, 0, 0); top.Controls.Add(g2, 1, 0); top.Controls.Add(actions, 2, 0);

            // 걸러 보기
            var filterBar = new FlowLayoutPanel { Dock = DockStyle.Top, AutoSize = true, Padding = new Padding(10, 6, 10, 0) };
            for (int i = 0; i < FilterKeys.Length; i++)
            {
                var rb = new RadioButton
                {
                    Appearance = Appearance.Button, AutoSize = true, Tag = FilterKeys[i], Text = FilterNames[i],
                    Margin = new Padding(0, 0, 4, 6), Padding = new Padding(4, 1, 4, 1), Checked = i == 0,
                };
                rb.CheckedChanged += OnFilter;
                filterButtons.Add(rb);
                filterBar.Controls.Add(rb);
            }
            filterBar.Controls.Add(new Label { Text = "차량번호 검색", AutoSize = true, Margin = new Padding(16, 6, 4, 0) });
            searchBox = new TextBox { Width = 140, Margin = new Padding(0, 2, 0, 0) };
            searchBox.TextChanged += (s, e) => RenderGrid();
            filterBar.Controls.Add(searchBox);
            clearFiltersButton = MakeButton("열 필터 지우기", OnClearColumnFilters);
            clearFiltersButton.Margin = new Padding(12, 0, 0, 6);
            clearFiltersButton.Enabled = false;
            filterBar.Controls.Add(clearFiltersButton);

            // 결과 표
            grid = new ResultGrid
            {
                Dock = DockStyle.Fill, AllowUserToAddRows = false, AllowUserToDeleteRows = false, AllowUserToResizeRows = false,
                RowHeadersVisible = false, SelectionMode = DataGridViewSelectionMode.CellSelect, BackgroundColor = SystemColors.Window,
                AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode.None,
                ClipboardCopyMode = DataGridViewClipboardCopyMode.EnableWithoutHeaderText, EditMode = DataGridViewEditMode.EditOnEnter,
            };
            grid.Columns.Add(new DataGridViewCheckBoxColumn
            {
                HeaderText = "선택", Width = CheckHeaderWidth("선택", 0), SortMode = DataGridViewColumnSortMode.NotSortable,
                ToolTipText = "머리글을 누르면 보이는 줄을 모두 선택하거나 모두 풀어요.",
            });
            grid.Columns.Add(new DataGridViewCheckBoxColumn
            {
                HeaderText = "완료", Width = CheckHeaderWidth("완료", grid.FilterButtonWidth), SortMode = DataGridViewColumnSortMode.NotSortable,
                ToolTipText = "머리글을 누르면 보이는 줄을 모두 완료 표시하거나 모두 풀어요. ▾를 누르면 완료·미완료로 걸러 봐요.",
            });
            int[] widths = { 130, 92, 120, 96, 80, 140, 150, 120, 80, 90, 200, 220, 220 };
            for (int i = 0; i < Rules.Headers.Length; i++)
            {
                var c = new DataGridViewTextBoxColumn
                {
                    HeaderText = Rules.Headers[i], Width = widths[i] + grid.FilterButtonWidth, ReadOnly = true, SortMode = DataGridViewColumnSortMode.Automatic,
                    ToolTipText = "머리글을 누르면 정렬해요. ▾를 누르면(또는 오른쪽 단추) 값을 골라서 걸러 봐요.",
                };
                c.HeaderCell.Style.Padding = new Padding(0, 0, grid.FilterButtonWidth, 0);   // ▾ 단추 자리
                if (i >= 2 && i <= 4) c.DefaultCellStyle.Alignment = DataGridViewContentAlignment.MiddleRight;
                grid.Columns.Add(c);
            }
            grid.CellDoubleClick += OnCellDoubleClick;
            grid.MouseDown += OnCheckMouseDown;
            grid.MouseMove += OnCheckMouseMove;
            grid.MouseUp += OnCheckMouseUp;
            grid.CurrentCellDirtyStateChanged += (s, e) =>
            {
                if (grid.IsCurrentCellDirty && grid.CurrentCell != null && grid.CurrentCell.ColumnIndex <= CDone)
                    grid.CommitEdit(DataGridViewDataErrorContexts.Commit);
            };
            grid.CellValueChanged += OnCheckChanged;
            grid.SortCompare += OnSortCompare;
            grid.CellToolTipTextNeeded += OnTip;
            grid.CellFormatting += OnCopyFormatting;
            grid.Filterable = column => column >= CDone;
            grid.FilterRequested += ShowColumnFilter;
            grid.ColumnHeaderMouseClick += OnHeaderClick;
            grid.CellPainting += OnHeaderPainting;

            // 아래: 슬랙 답변 · 복사
            var bottom = new TableLayoutPanel { Dock = DockStyle.Bottom, Height = 150, Padding = new Padding(10, 4, 10, 6), ColumnCount = 2 };
            bottom.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 70));
            bottom.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 30));
            var g3 = Group("슬랙봇 답변 반영 — 한 줄에 '차량번호 - 금액' (여러 금액은 '1,000 / 2,000 = 3,000', X = 0원, 확인중 = 대기)");
            slackBox = PlainBox();
            var sb = new FlowLayoutPanel { Dock = DockStyle.Right, Width = 110, Padding = new Padding(8, 0, 0, 0) };
            sb.Controls.Add(MakeButton("답변 반영", OnSlack));
            g3.Controls.Add(slackBox); g3.Controls.Add(sb);
            var g4 = Group("복사 — 체크한 줄이 있으면 체크한 줄만");
            var outPanel = new FlowLayoutPanel { Dock = DockStyle.Fill };
            outPanel.Controls.Add(MakeButton("차량번호 복사", OnCopyPlates));
            outPanel.Controls.Add(MakeButton("표 복사", OnCopyTable));
            g4.Controls.Add(outPanel);
            bottom.Controls.Add(g3, 0, 0); bottom.Controls.Add(g4, 1, 0);

            var strip = new StatusStrip();
            status = new ToolStripStatusLabel { Spring = true, TextAlign = ContentAlignment.MiddleLeft };
            totals = new ToolStripStatusLabel { TextAlign = ContentAlignment.MiddleRight, Font = new Font(Font, FontStyle.Bold) };
            strip.Items.Add(status);
            strip.Items.Add(totals);

            // Dock은 나중에 넣은 컨트롤부터 자리를 잡아요.
            Controls.Add(grid);
            Controls.Add(filterBar);
            Controls.Add(top);
            Controls.Add(bottom);
            Controls.Add(strip);
        }

        // '선택'·'완료' 머리글 너비: 체크 칸 + 글자 (+ ▾ 단추)
        int CheckHeaderWidth(string text, int button) =>
            5 + 16 * grid.DeviceDpi / 96 + 2 + TextRenderer.MeasureText(text, Font).Width + 6 + button;

        void SetStatus(string text) => status.Text = text;

        // ───────────── 입력 ─────────────
        void UpdateVehicleInfo()
        {
            parsed = Rules.ParseInput(vehiclesBox.Text);
            vehiclesInfo.Text = $"차량 {parsed.Vehicles.Count}대 · 형식 오류 {parsed.Invalid.Count}줄 · 입력 중복 {parsed.Duplicates}건";
            vehiclesInfo.ForeColor = parsed.Invalid.Count > 0 ? Color.Firebrick : SystemColors.ControlText;
        }

        void ClearResults(string why)
        {
            if (results == null) return;
            results = null;
            ResetUndo();
            ResetColumnFilters();
            grid.Rows.Clear();
            RenderFilters();
            UpdateTotals();
            SetStatus(why);
        }

        void OnDragEnter(object sender, DragEventArgs e)
        {
            if (e.Data.GetDataPresent(DataFormats.FileDrop)) e.Effect = DragDropEffects.Copy;
        }

        void OnDragDrop(object sender, DragEventArgs e)
        {
            if (e.Data.GetData(DataFormats.FileDrop) is string[] paths) AddFiles(paths);
        }

        void OnAddFiles(object sender, EventArgs e)
        {
            using (var dlg = new OpenFileDialog { Filter = "엑셀 파일 (*.xlsx)|*.xlsx|모든 파일 (*.*)|*.*", Multiselect = true, Title = "업체 파일 선택 (여러 개 가능)" })
                if (dlg.ShowDialog(this) == DialogResult.OK) AddFiles(dlg.FileNames);
        }

        void OnRemoveFiles(object sender, EventArgs e)
        {
            if (fileList.SelectedItems.Count == 0) return;
            foreach (ListViewItem it in fileList.SelectedItems) files.Remove((VendorFile)it.Tag);
            RenderFiles();
            ClearResults("업체 파일이 바뀌어서 결과를 지웠어요. 다시 조회해 주세요.");
        }

        void AddFiles(string[] paths)
        {
            var errors = new List<string>();
            int added = 0;
            Cursor = Cursors.WaitCursor;
            try
            {
                foreach (string path in paths)
                {
                    string name = Path.GetFileName(path);
                    if (files.Any(f => string.Equals(f.Path, path, StringComparison.OrdinalIgnoreCase))) { errors.Add(name + ": 이미 첨부했어요."); continue; }
                    try
                    {
                        var f = LoadVendor(path);
                        if (f == null) continue;   // 암호 입력을 건너뜀
                        files.Add(f);
                        added++;
                    }
                    catch (Exception ex) { errors.Add(name + ": " + ex.Message); }
                }
            }
            finally { Cursor = Cursors.Default; }
            RenderFiles();
            if (added > 0) ClearResults("업체 파일이 바뀌어서 결과를 지웠어요. 다시 조회해 주세요.");
            if (errors.Count > 0)
                MessageBox.Show(this, "읽지 못한 파일이 있어요.\r\n\r\n" + string.Join("\r\n", errors), Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            else if (added > 0)
                SetStatus($"업체 파일 {added}개를 첨부했어요.");
        }

        VendorFile LoadVendor(string path)
        {
            var info = new FileInfo(path);
            if (!string.Equals(info.Extension, ".xlsx", StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException(".xlsx 파일만 지원해요. 예전 .xls 파일이면 엑셀에서 .xlsx로 저장해 주세요.");
            if (info.Length > MaxFileBytes) throw new InvalidOperationException("한 파일은 40MB까지 지원해요.");
            byte[] bytes = File.ReadAllBytes(path);
            if (OfficeCrypto.IsEncrypted(bytes) && lastPassword != null)
            {
                try { bytes = OfficeCrypto.Decrypt(bytes, lastPassword); }
                catch (WrongPasswordException) { }
            }
            if (OfficeCrypto.IsEncrypted(bytes))
            {
                bool retry = false;
                while (true)
                {
                    using (var dlg = new PasswordDialog(info.Name, retry))
                    {
                        Cursor = Cursors.Default;
                        if (dlg.ShowDialog(this) != DialogResult.OK) return null;
                        Cursor = Cursors.WaitCursor;
                        try { bytes = OfficeCrypto.Decrypt(bytes, dlg.Password); lastPassword = dlg.Password; break; }
                        catch (WrongPasswordException) { retry = true; }
                    }
                }
            }
            var file = Rules.ReadSheets(XlsxReader.Read(bytes, 100100), info.Name);
            file.Path = path;
            return file;
        }

        void RenderFiles()
        {
            fileList.BeginUpdate();
            fileList.Items.Clear();
            foreach (var f in files)
            {
                var notes = new List<string>(f.Warnings);
                if (f.Ignored > 0) notes.Insert(0, $"차량번호가 아닌 줄 {f.Ignored}개는 건너뜀");
                var it = new ListViewItem(new[] { f.Name, Rules.VendorsOf(f), string.Join(", ", f.Sheets), f.Records.Count.ToString("N0"), string.Join(" / ", notes) })
                {
                    ToolTipText = string.Join("\r\n", notes), Tag = f,
                };
                if (f.Warnings.Count > 0) it.ForeColor = Color.DarkOrange;
                fileList.Items.Add(it);
            }
            fileList.EndUpdate();
        }

        // ───────────── 조회 ─────────────
        void OnRun(object sender, EventArgs e)
        {
            UpdateVehicleInfo();
            if (parsed.Vehicles.Count == 0 || files.Count == 0)
            {
                MessageBox.Show(this, "차량목록과 업체 파일을 모두 넣어 주세요.", Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
                return;
            }
            try { results = Rules.Lookup(parsed.Vehicles, files); }
            catch (Exception ex)
            {
                MessageBox.Show(this, "조회 중 오류가 났어요.\r\n" + ex.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
                return;
            }
            slackBox.Clear();
            ResetColumnFilters();
            RenderAll();
            SetStatus($"조회 완료 · 차량번호 {Rules.Unique(results).Count}대 · 입력 중복 {parsed.Duplicates}건"
                + (parsed.Invalid.Count > 0 ? $" · 형식 오류로 뺀 줄 {parsed.Invalid.Count}개" : ""));
        }

        void OnReset(object sender, EventArgs e)
        {
            if (MessageBox.Show(this, "차량목록, 첨부 파일, 결과를 모두 지울까요?", Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            files.Clear();
            RenderFiles();
            results = null;
            lastPassword = null;
            vehiclesBox.Clear();
            slackBox.Clear(); searchBox.Clear();
            ResetUndo();
            ResetColumnFilters();
            grid.Rows.Clear();
            RenderFilters();
            UpdateTotals();
            SetStatus("모두 지웠어요.");
        }

        // ───────────── 표시 ─────────────
        // exceptColumn: 그 열의 필터는 빼고 봐요 (필터 창에 고를 값을 보여 줄 때)
        List<Result> VisibleRows(int exceptColumn = -1)
        {
            if (results == null) return new List<Result>();
            string q = Regex.Replace(searchBox.Text, @"\s", "");
            return results.Where(r => Rules.Includes(r, filter) && (q.Length == 0 || r.Plate.Contains(q))
                && GridText.Passes(r, columnFilters, exceptColumn)).ToList();
        }

        void RenderFilters()
        {
            foreach (var rb in filterButtons)
            {
                string key = (string)rb.Tag;
                string name = FilterNames[Array.IndexOf(FilterKeys, key)];
                rb.Text = results == null ? name : $"{name} {Rules.Unique(results.Where(r => Rules.Includes(r, key))).Count}";
            }
        }

        void RenderAll() { RenderFilters(); RenderGrid(); }

        void UpdateTotals()
        {
            if (results == null) { totals.Text = ""; return; }
            var picked = Picked();
            var t = Rules.Totals(picked ?? ShownRows());
            totals.Text = $"{(picked != null ? "체크한" : "현재 목록")} {t.Count}대 합계 · 주유비 {t.Amount:N0}원 · 탁송비 {t.Fee:N0}원 · 부가세 {t.Vat:N0}원";
        }

        internal static string MoneyText(Result r, int column, bool plain) => GridText.MoneyText(r, column, plain);

        // Ctrl+C로 칸을 복사할 때: 금액 칸은 화면 표시(35,000)와 달리 쉼표 없이 숫자만(35000) 내보내요.
        void OnCopyFormatting(object sender, DataGridViewCellFormattingEventArgs e)
        {
            if (!grid.Copying || e.RowIndex < 0 || e.ColumnIndex < CAmount || e.ColumnIndex > CVat) return;
            if (!(grid.Rows[e.RowIndex].Tag is Result r)) return;
            e.Value = MoneyText(r, e.ColumnIndex, true);
            e.FormattingApplied = true;
        }

        void FillRow(DataGridViewRow row, Result r)
        {
            row.Cells[CDone].Value = r.Done;
            for (int i = CSchedule; i < row.Cells.Count; i++) row.Cells[i].Value = GridText.Text(r, i);
            row.Tag = r;
            PaintRow(row, r);
        }

        static void PaintRow(DataGridViewRow row, Result r)
        {
            Color back = SystemColors.Window;
            if (Rules.Unresolved(r)) back = Color.FromArgb(255, 244, 204);
            if (r.Copied) back = Color.FromArgb(221, 235, 255);
            if (r.Done) back = Color.FromArgb(222, 245, 226);
            row.DefaultCellStyle.BackColor = back;
            row.Cells[CStatus].Style.ForeColor = r.Status == "missing" ? Color.Firebrick
                : r.Status == "confirmed" ? Color.DarkGreen : Rules.InProgress(r) ? Color.RoyalBlue : SystemColors.ControlText;
            row.Cells[CSchedule].Style.ForeColor = r.ScheduleConflict ? Color.DarkOrange : SystemColors.ControlText;
            row.Cells[CFee].Style.ForeColor = r.FeeConflict ? Color.DarkOrange : r.ScheduleConflict ? SystemColors.GrayText : SystemColors.ControlText;
        }

        void RenderGrid()
        {
            ResetUndo();
            rendering = true;
            try
            {
                grid.SuspendLayout();
                grid.Rows.Clear();
                foreach (var r in VisibleRows())
                {
                    int i = grid.Rows.Add();
                    FillRow(grid.Rows[i], r);
                    grid.Rows[i].Cells[CPick].Value = false;
                }
                // 정렬해 둔 열이 있으면 다시 그릴 때도 그 순서를 지켜요.
                if (grid.SortedColumn != null && grid.Rows.Count > 0)
                    grid.Sort(grid.SortedColumn, grid.SortOrder == SortOrder.Descending ? ListSortDirection.Descending : ListSortDirection.Ascending);
                grid.ResumeLayout();
            }
            finally { rendering = false; }
            grid.Invalidate();
            UpdateTotals();
        }

        void RefreshRow(Result r)
        {
            rendering = true;
            try
            {
                foreach (DataGridViewRow row in grid.Rows)
                    if (row.Tag == r) FillRow(row, r);
            }
            finally { rendering = false; }
            UpdateTotals();
        }

        void OnFilter(object sender, EventArgs e)
        {
            var rb = (RadioButton)sender;
            if (!rb.Checked) return;
            filter = (string)rb.Tag;
            RenderGrid();
        }

        // ───────────── 전체 선택 · 열 필터 ─────────────
        void ResetColumnFilters()
        {
            columnFilters.Clear();
            UpdateColumnFilterUi();
        }

        void UpdateColumnFilterUi()
        {
            if (clearFiltersButton == null) return;
            clearFiltersButton.Enabled = columnFilters.Count > 0;
            clearFiltersButton.Text = columnFilters.Count > 0 ? $"열 필터 지우기 ({columnFilters.Count})" : "열 필터 지우기";
            grid.Invalidate();
        }

        void OnClearColumnFilters(object sender, EventArgs e)
        {
            if (columnFilters.Count == 0) return;
            ResetColumnFilters();
            RenderGrid();
            SetStatus("열 필터를 모두 지웠어요.");
        }

        // 머리글의 ▾ (또는 오른쪽 단추): 그 열의 값을 골라서 걸러 봐요.
        void ShowColumnFilter(int column)
        {
            if (results == null) { SetStatus("먼저 [차량 조회]를 눌러 주세요."); return; }
            string name = grid.Columns[column].HeaderText;
            columnFilters.TryGetValue(column, out HashSet<string> current);
            var values = GridText.Values(VisibleRows(column), column);
            using (var dlg = new FilterDialog(name, values, current))
            {
                var cell = grid.GetCellDisplayRectangle(column, -1, true);
                var at = grid.PointToScreen(new Point(Math.Max(cell.Left, 0), cell.Bottom));
                var area = Screen.FromControl(grid).WorkingArea;
                dlg.Location = new Point(Math.Max(area.Left, Math.Min(at.X, area.Right - dlg.Width)), Math.Max(area.Top, Math.Min(at.Y, area.Bottom - dlg.Height)));
                var answer = dlg.ShowDialog(this);
                // 모두 골랐으면 거르지 않는 것과 같아요 (null).
                HashSet<string> next = answer == DialogResult.Abort ? null
                    : answer != DialogResult.OK || dlg.Chosen == null || dlg.Chosen.Count == 0 ? current
                    : dlg.Chosen.Count == values.Count ? null : dlg.Chosen;
                if (next == current || (next != null && current != null && next.SetEquals(current))) return;   // 바뀐 게 없으면 그대로 둬요
                if (next == null) columnFilters.Remove(column);
                else columnFilters[column] = next;
            }
            UpdateColumnFilterUi();
            RenderGrid();
            SetStatus(columnFilters.ContainsKey(column)
                ? $"'{name}' 열을 걸러서 {grid.Rows.Count}줄을 보여 줘요. [열 필터 지우기]로 모두 풀 수 있어요."
                : $"'{name}' 열 필터를 풀었어요.");
        }

        // '선택'·'완료' 머리글을 누르면 보이는 줄을 모두 체크하거나 모두 풀어요 (되돌리기 가능).
        void OnHeaderClick(object sender, DataGridViewCellMouseEventArgs e)
        {
            if (e.Button != MouseButtons.Left || (e.ColumnIndex != CPick && e.ColumnIndex != CDone) || grid.Rows.Count == 0) return;
            int column = e.ColumnIndex;
            grid.EndEdit();
            bool value = HeaderCheckState(column) != CheckState.Checked;
            ResetUndo();
            recordingChecks = bulkChecks = true;
            try
            {
                foreach (DataGridViewRow row in grid.Rows)
                {
                    var cell = row.Cells[column];
                    if (cell.Value is bool b && b == value) continue;
                    oldChecks[cell] = !value;
                    cell.Value = value;
                }
            }
            finally { recordingChecks = bulkChecks = false; }
            grid.RefreshEdit();   // 편집 중인 현재 칸도 바뀐 값으로 다시 보여 줘요
            int changed = oldChecks.Count;
            undoButton.Enabled = changed > 0;
            grid.InvalidateCell(column, -1);
            UpdateTotals();
            string what = column == CPick ? "선택" : "완료 표시";
            SetStatus(value ? $"보이는 {grid.Rows.Count}줄을 모두 {what}했어요. [작업 되돌리기]로 되돌릴 수 있어요."
                : $"{what}를 모두 풀었어요 ({changed}줄). [작업 되돌리기]로 되돌릴 수 있어요.");
        }

        CheckState HeaderCheckState(int column)
        {
            int n = 0;
            foreach (DataGridViewRow row in grid.Rows)
                if (row.Cells[column].Value is bool b && b) n++;
            return n == 0 ? CheckState.Unchecked : n == grid.Rows.Count ? CheckState.Checked : CheckState.Indeterminate;
        }

        // 머리글 그리기: '선택'·'완료'에는 전체 선택 체크 칸, 걸러 볼 수 있는 열에는 ▾ 단추
        void OnHeaderPainting(object sender, DataGridViewCellPaintingEventArgs e)
        {
            if (e.RowIndex != -1 || e.ColumnIndex < 0) return;
            int column = e.ColumnIndex;
            bool filterable = grid.Filterable(column);
            int button = filterable ? grid.FilterButtonWidth : 0;
            var cell = e.CellBounds;
            if (cell.Width < button + 4) { filterable = false; button = 0; }   // 좁힌 열에는 ▾를 그리지 않아요
            var clip = e.Graphics.Clip;
            e.Graphics.SetClip(cell, System.Drawing.Drawing2D.CombineMode.Intersect);
            try { PaintHeader(e, column, filterable, button); }
            finally { e.Graphics.Clip = clip; clip.Dispose(); }
            e.Handled = true;
        }

        void PaintHeader(DataGridViewCellPaintingEventArgs e, int column, bool filterable, int button)
        {
            var cell = e.CellBounds;
            if (column <= CDone)
            {
                e.Paint(e.ClipBounds, DataGridViewPaintParts.Background | DataGridViewPaintParts.Border);
                var state = HeaderCheckState(column);
                var box = state == CheckState.Checked ? System.Windows.Forms.VisualStyles.CheckBoxState.CheckedNormal
                    : state == CheckState.Indeterminate ? System.Windows.Forms.VisualStyles.CheckBoxState.MixedNormal
                    : System.Windows.Forms.VisualStyles.CheckBoxState.UncheckedNormal;
                Size glyph = CheckBoxRenderer.GetGlyphSize(e.Graphics, box);
                var at = new Point(cell.Left + 5, cell.Top + (cell.Height - glyph.Height) / 2);
                CheckBoxRenderer.DrawCheckBox(e.Graphics, at, box);
                var textArea = Rectangle.FromLTRB(at.X + glyph.Width + 2, cell.Top, cell.Right - button - 1, cell.Bottom);
                TextRenderer.DrawText(e.Graphics, grid.Columns[column].HeaderText, e.CellStyle.Font, textArea, e.CellStyle.ForeColor,
                    TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
            }
            else e.Paint(e.ClipBounds, DataGridViewPaintParts.All);

            if (filterable)
            {
                bool active = columnFilters.ContainsKey(column);
                int side = Math.Min(button - 4, cell.Height - 6);
                var r = new Rectangle(cell.Right - button + 1, cell.Top + (cell.Height - side) / 2, side, side);
                using (var back = new SolidBrush(active ? SystemColors.Highlight : SystemColors.Window))
                    e.Graphics.FillRectangle(back, r);
                using (var pen = new Pen(active ? SystemColors.Highlight : SystemColors.ControlDark))
                    e.Graphics.DrawRectangle(pen, r);
                int cx = r.Left + r.Width / 2, cy = r.Top + r.Height / 2, w = Math.Max(3, side / 4);
                using (var ink = new SolidBrush(active ? SystemColors.HighlightText : SystemColors.ControlText))
                    e.Graphics.FillPolygon(ink, new[] { new Point(cx - w, cy - w / 2), new Point(cx + w + 1, cy - w / 2), new Point(cx, cy + w - w / 2 + 1) });
            }
        }

        // 금액 칸은 숫자로 정렬해요 (빈칸·글자는 맨 앞).
        static double SortValue(object v) =>
            double.TryParse((v?.ToString() ?? "").Replace(",", ""), NumberStyles.Float, CultureInfo.InvariantCulture, out double n) ? n : -1e300;

        void OnSortCompare(object sender, DataGridViewSortCompareEventArgs e)
        {
            if (e.Column.Index < CAmount || e.Column.Index > CVat) return;
            e.SortResult = SortValue(e.CellValue1).CompareTo(SortValue(e.CellValue2));
            e.Handled = true;
        }

        // ───────────── 체크 칸 끌기 ─────────────
        void OnCheckMouseDown(object sender, MouseEventArgs e)
        {
            checkDragStart = null;
            checkDragging = recordingChecks = false;
            if (e.Button != MouseButtons.Left) return;
            var hit = grid.HitTest(e.X, e.Y);
            if (hit.RowIndex < 0 || (hit.ColumnIndex != CPick && hit.ColumnIndex != CDone)) return;
            checkDragStart = grid.Rows[hit.RowIndex].Cells[hit.ColumnIndex];
            checkDragRow = hit.RowIndex;
            checkDragValue = !(checkDragStart.Value is bool b && b);
        }

        void OnCheckMouseMove(object sender, MouseEventArgs e)
        {
            if (e.Button != MouseButtons.Left) { checkDragStart = null; return; }
            if (checkDragStart == null || checkDragStart.DataGridView != grid) return;
            var hit = grid.HitTest(e.X, e.Y);
            int column = checkDragStart.ColumnIndex;
            if (hit.RowIndex < 0 || hit.ColumnIndex != column || hit.RowIndex == checkDragRow) return;

            if (!checkDragging) { ResetUndo(); recordingChecks = true; }
            checkDragging = true;
            for (int row = Math.Min(checkDragRow, hit.RowIndex); row <= Math.Max(checkDragRow, hit.RowIndex); row++)
            {
                var cell = grid.Rows[row].Cells[column];
                if (!grid.Rows[row].Visible || Equals(cell.Value, checkDragValue)) continue;
                if (!oldChecks.ContainsKey(cell)) oldChecks.Add(cell, cell.Value is bool b && b);
                cell.Value = checkDragValue;
                undoButton.Enabled = true;
            }
            checkDragRow = hit.RowIndex;
        }

        void OnCheckMouseUp(object sender, MouseEventArgs e)
        {
            if (e.Button != MouseButtons.Left || checkDragStart == null) return;
            recordingChecks = false;
            var start = checkDragStart;
            checkDragStart = null;
            if (!checkDragging || start.DataGridView != grid) return;
            // 시작 칸 위에서 놓으면 표의 기본 클릭이 다시 뒤집을 수 있어서 끝난 뒤 맞춰요.
            var hit = grid.HitTest(e.X, e.Y);
            bool value = checkDragValue;
            if (hit.RowIndex == start.RowIndex && hit.ColumnIndex == start.ColumnIndex)
                BeginInvoke(new Action(() => { if (start.DataGridView == grid && !Equals(start.Value, value)) start.Value = value; }));
        }

        void OnCheckChanged(object sender, DataGridViewCellEventArgs e)
        {
            if (rendering || e.RowIndex < 0 || e.ColumnIndex < 0 || e.ColumnIndex > CDone) return;
            if (!recordingChecks && checkDragStart != null && !checkDragging) ResetUndo();
            grid.InvalidateCell(e.ColumnIndex, -1);   // 머리글의 전체 선택 체크 칸
            if (e.ColumnIndex == CPick && !bulkChecks) UpdateTotals();
            if (e.ColumnIndex != CDone) return;
            var row = grid.Rows[e.RowIndex];
            var r = (Result)row.Tag;
            r.Done = row.Cells[CDone].Value is bool b && b;
            PaintRow(row, r);
        }

        void OnTip(object sender, DataGridViewCellToolTipTextNeededEventArgs e)
        {
            if (e.RowIndex < 0 || !(grid.Rows[e.RowIndex].Tag is Result r)) return;
            if ((e.ColumnIndex == CSchedule && r.ScheduleConflict) || (e.ColumnIndex == CFee && r.FeeConflict))
                e.ToolTipText = "두 번 눌러서 맞는 기록을 골라 주세요.";
            else if (e.ColumnIndex >= CSchedule)
                e.ToolTipText = (r.Sources.Length > 0 ? "원본: " + r.Sources + "\r\n" : "") + "두 번 누르면 값을 복사해요.";
        }

        // 두 번 누르기: 중첩 칸이면 고르기, 아니면 값 복사 (숫자는 쉼표 없이)
        void OnCellDoubleClick(object sender, DataGridViewCellEventArgs e)
        {
            if (e.RowIndex < 0 || e.ColumnIndex < CSchedule) return;
            var row = grid.Rows[e.RowIndex];
            var r = (Result)row.Tag;
            if ((e.ColumnIndex == CSchedule && r.ScheduleConflict) || (e.ColumnIndex == CFee && (r.FeeConflict || r.ScheduleConflict)))
            {
                bool schedule = r.ScheduleConflict;
                using (var dlg = new ChoiceDialog(schedule ? "탁송일정 고르기" : "탁송비용 고르기", r.Plate, schedule ? r.ScheduleCandidates : r.FeeCandidates, !schedule))
                {
                    if (dlg.ShowDialog(this) != DialogResult.OK || dlg.ChosenId < 0) return;
                    ResetUndo();
                    Rules.UseCandidate(r, schedule, dlg.ChosenId);
                }
                RefreshRow(r);
                RenderFilters();
                SetStatus(r.Plate + ": 고른 기록으로 바꿨어요.");
                return;
            }
            string text = e.ColumnIndex == CAmount ? (r.SlackPending ? "확인 중" : r.HasAmount ? Rules.Plain(r.Amount) : "")
                : e.ColumnIndex == CFee ? (r.HasFee ? Rules.Plain(r.Fee) : "")
                : e.ColumnIndex == CVat ? (r.HasVat ? Rules.Plain(r.Vat) : "")
                : row.Cells[e.ColumnIndex].Value?.ToString() ?? "";
            if (text.Length == 0) return;
            if (TryCopy(text)) SetStatus("복사했어요: " + text);
        }

        bool TryCopy(string text)
        {
            try { Clipboard.SetText(text); return true; }
            catch (ExternalException) { SetStatus("복사하지 못했어요. 다시 시도해 주세요."); return false; }
        }

        // ───────────── 복사 ─────────────
        // 지금 표에 보이는 줄 (보이는 순서대로). 합계와 복사는 화면에 보이는 것을 그대로 써요.
        List<Result> ShownRows() => grid.Rows.Cast<DataGridViewRow>().Select(row => row.Tag).OfType<Result>().ToList();

        List<Result> Picked()
        {
            var list = grid.Rows.Cast<DataGridViewRow>().Where(row => row.Cells[CPick].Value is bool b && b).Select(row => (Result)row.Tag).ToList();
            return list.Count > 0 ? list : null;
        }

        void OnCopyPlates(object sender, EventArgs e)
        {
            if (results == null) { MessageBox.Show(this, "먼저 [차량 조회]를 눌러 주세요.", Text, MessageBoxButtons.OK, MessageBoxIcon.Information); return; }
            var rows = Rules.Unique(Picked() ?? ShownRows());
            if (rows.Count == 0) { SetStatus("현재 목록에 복사할 차량이 없어요."); return; }
            string text = filter == "slack" ? Rules.InquiryText(rows) : string.Join("\n", rows.Select(r => r.Plate));
            if (!TryCopy(text.Replace("\n", "\r\n"))) return;
            var marked = new HashSet<string>(rows.Select(r => r.Plate));
            foreach (var r in results.Where(r => marked.Contains(r.Plate))) r.Copied = true;
            foreach (DataGridViewRow row in grid.Rows) PaintRow(row, (Result)row.Tag);
            SetStatus($"차량번호 {rows.Count}대를 복사했어요.");
        }

        void OnCopyTable(object sender, EventArgs e)
        {
            if (results == null) { MessageBox.Show(this, "먼저 [차량 조회]를 눌러 주세요.", Text, MessageBoxButtons.OK, MessageBoxIcon.Information); return; }
            var rows = Rules.Unique(Picked() ?? ShownRows());
            if (rows.Count == 0) { SetStatus("현재 목록에 복사할 차량이 없어요."); return; }
            int pending = rows.Count(Rules.Unresolved);
            if (pending > 0 && MessageBox.Show(this, $"{pending}대는 일정 또는 탁송비용을 아직 고르지 않아서 그 칸이 비어 있어요. 그대로 복사할까요?", Text,
                    MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) return;
            if (TryCopy(Rules.TableText(rows))) SetStatus($"{rows.Count}대를 표로 복사했어요. 엑셀이나 슬랙에 붙여넣으면 돼요.");
        }

        // ───────────── 슬랙봇 답변 · 되돌리기 ─────────────
        void ResetUndo()
        {
            oldChecks.Clear();
            oldReplies.Clear();
            if (undoButton != null) undoButton.Enabled = false;
        }

        void OnUndo(object sender, EventArgs e)
        {
            if (oldReplies.Count > 0)
            {
                foreach (var entry in oldReplies) entry.Key.RestoreReply(entry.Value);
                RenderAll();
            }
            else
            {
                bulkChecks = true;
                try
                {
                    foreach (var entry in oldChecks)
                        if (entry.Key.DataGridView == grid) entry.Key.Value = entry.Value;
                }
                finally { bulkChecks = false; }
                grid.RefreshEdit();
                UpdateTotals();
            }
            ResetUndo();
            SetStatus("마지막 작업을 되돌렸어요.");
        }

        void OnSlack(object sender, EventArgs e)
        {
            if (results == null) { MessageBox.Show(this, "먼저 [차량 조회]를 눌러 주세요.", Text, MessageBoxButtons.OK, MessageBoxIcon.Information); return; }
            if (slackBox.Text.Trim().Length == 0) { SetStatus("슬랙봇 답변을 붙여넣어 주세요."); return; }
            var before = results.Where(r => r.CInquiry).ToDictionary(r => r, r => r.SnapshotReply());
            var o = Rules.ApplySlackReplies(slackBox.Text, results);
            if (o.Applied > 0)
            {
                RenderAll();   // 되돌리기 기록을 지우므로 그 뒤에 남겨요
                oldReplies = before;
                undoButton.Enabled = true;
            }
            string msg = $"{o.Applied}대에 답변을 반영했어요.";
            if (o.Issues.Count > 0)
                MessageBox.Show(this, msg + "\r\n\r\n확인할 줄:\r\n" + string.Join("\r\n", o.Issues), Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            SetStatus(msg);
        }
    }
}
