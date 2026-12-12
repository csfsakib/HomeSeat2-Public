using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Windows.Forms;

sealed class Configuration : Form
{
    static readonly string[] Kinds = { "Display", "Keyboard", "Mouse" };
    readonly ComboBox[] slots = new ComboBox[6];
    readonly Label status = new Label();
    readonly Label inventory = new Label();
    readonly Button refresh = new Button(), start = new Button(), stop = new Button();
    readonly string path;
    bool detected;

    sealed class Choice
    {
        public string Id, Label;
        public bool Available;
        public Choice(string id, string label, bool available = true)
        { Id = id; Label = label; Available = available; }
        public override string ToString() { return Label; }
    }

    static Label Caption(Control parent, string title, int x, int y, int size)
    {
        var label = new Label { Text = title, AutoSize = true, Location = new Point(x,y),
            Font = new Font("Segoe UI", size, FontStyle.Bold) };
        parent.Controls.Add(label);
        return label;
    }

    void ActionButton(Button button, string title, int x, int width, Action action)
    {
        button.Text = title;
        button.SetBounds(x, 380, width, 37);
        button.Click += delegate { action(); };
        Controls.Add(button);
    }

    public Configuration(string file)
    {
        path = file;
        Text = "HomeSeat 2 | Workstation configuration";
        Font = new Font("Segoe UI", 10);
        AutoScaleMode = AutoScaleMode.Font;
        ClientSize = new Size(800, 495);
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        BackColor = Color.FromArgb(244,247,249);
        Caption(this, "Workstation configuration", 20, 14, 19);
        inventory.SetBounds(24,55,748,23);
        Controls.Add(inventory);
        for (int seat = 0; seat < 2; seat++)
        {
            var panel = new Panel { BackColor = Color.White };
            panel.SetBounds(22 + seat * 386, 86, 370, 232);
            Controls.Add(panel);
            Caption(panel, "Workstation " + (seat + 1), 14, 9, 14);
            for (int kind = 0; kind < 3; kind++)
            {
                int y = 44 + 61 * kind;
                Caption(panel, Kinds[kind], 15, y, 10);
                var box = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList,
                    AccessibleName = "Workstation " + (seat+1) + " " + Kinds[kind] };
                box.SetBounds(16,y+22,337,28);
                panel.Controls.Add(box);
                slots[seat*3+kind] = box;
            }
        }
        var limits = new Label { Text = "Experimental: Start and Stop control a configuration preview.\r\nNot Implemented: hardware binding, independent cursors, input routing and Windows session isolation." };
        limits.SetBounds(24,325,755,52);
        Controls.Add(limits);
        ActionButton(refresh, "Refresh devices", 22, 146, delegate { Detect(Selections()); });
        ActionButton(new Button(), "Save configuration", 177, 164, SavePlan);
        ActionButton(start, "Start Workstations", 423, 170, StartPreview);
        ActionButton(stop, "Stop Workstations", 602, 170, delegate { Running(false); });
        status.SetBounds(24,430,750,58);
        Controls.Add(status);
        Running(false);
        string[] saved = new string[6];
        string error = null;
        try {
            if (File.Exists(path)) {
                var lines = File.ReadAllLines(path);
                if (lines.Length != 7 || lines[0] != "HomeSeat2-v1")
                    throw new InvalidDataException("Unknown configuration format.");
                saved = lines.Skip(1).ToArray();
            }
        } catch (Exception ex) { error = ex.Message; }
        Detect(saved);
        if (error != null) status.Text = "Load failed: " + error;
    }

    string[] Selections()
    {
        return slots.Select(s => ((Choice)s.SelectedItem).Id).ToArray();
    }

    void Detect(string[] selected)
    {
        var lists = Kinds.Select(k => new List<Choice>()).ToArray();
        detected = false;
        try {
            foreach (var screen in Screen.AllScreens)
                lists[0].Add(new Choice(screen.DeviceName, screen.DeviceName + "  " +
                    screen.Bounds.Width + " x " + screen.Bounds.Height));
            var info = new ProcessStartInfo(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,
                "homeseat-inventory.exe")) { UseShellExecute = false, RedirectStandardOutput = true, CreateNoWindow = true };
            using (var proc = Process.Start(info)) {
                string output = proc.StandardOutput.ReadToEnd();
                proc.WaitForExit();
                if (proc.ExitCode != 0) throw new IOException("Input inventory incomplete. Refresh to retry.");
                foreach (string line in output.Split('\n')) {
                    string[] parts = line.TrimEnd('\r').Split('\t');
                    if (parts.Length != 2) continue;
                    int k = parts[0] == "keyboard" ? 1 : parts[0] == "mouse" ? 2 : -1;
                    if (k > 0) lists[k].Add(new Choice(parts[1], Kinds[k] + " " + (lists[k].Count+1) + "  " + parts[1]));
                }
            }
            detected = true;
            inventory.Text = String.Format("Detected in this session     {0} display     {1} keyboard     {2} mouse",
                lists[0].Count, lists[1].Count, lists[2].Count);
        } catch (Exception ex) { inventory.Text = "Detection failed: " + ex.Message; }
        for (int i = 0; i < slots.Length; i++) {
            var box = slots[i];
            int k = i % 3;
            box.Items.Clear();
            box.Items.Add(new Choice("", "Unassigned"));
            foreach (Choice item in lists[k]) box.Items.Add(item);
            for (int n = 1; n <= 2; n++)
                box.Items.Add(new Choice("demo-" + k + "-" + n, "Simulated " + Kinds[k] + " " + n));
            var match = box.Items.Cast<Choice>().FirstOrDefault(c => c.Id == selected[i]);
            if (match == null && !String.IsNullOrEmpty(selected[i])) {
                match = new Choice(selected[i], "Unavailable: " + selected[i], false);
                box.Items.Add(match);
            }
            box.SelectedItem = match ?? box.Items[0];
        }
    }

    bool Valid(bool complete)
    {
        for (int i = 0; i < slots.Length; i++) {
            Choice c = (Choice)slots[i].SelectedItem;
            if (complete && (c.Id == "" || !c.Available)) {
                status.Text = "Choose an available " + Kinds[i%3] + " for Workstation " + (i/3+1) + ".";
                return false;
            }
            if (i >= 3 && c.Id != "" && c.Id == ((Choice)slots[i-3].SelectedItem).Id) {
                status.Text = "Both workstations selected the same " + Kinds[i%3] + ". Choose distinct devices.";
                return false;
            }
        }
        return true;
    }

    void SavePlan()
    {
        if (!Valid(false)) return;
        try {
            string temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
            File.WriteAllLines(temp, new[] {"HomeSeat2-v1"}.Concat(Selections()).ToArray());
            if (File.Exists(path)) File.Replace(temp,path,null); else File.Move(temp,path);
            status.Text = "Configuration saved to " + path;
        } catch (Exception ex) { status.Text = "Save failed: " + ex.Message; }
    }

    void StartPreview()
    {
        Detect(Selections());
        if (!detected) { status.Text = "Device detection must succeed before starting the preview."; return; }
        if (Valid(true)) Running(true);
    }

    void Running(bool active)
    {
        foreach (var box in slots) box.Enabled = !active;
        refresh.Enabled = start.Enabled = !active;
        stop.Enabled = active;
        status.Text = active ? "Experimental preview running for both workstations. Windows sessions created: 0."
                             : "Preview stopped. Choose detected or simulated devices.";
    }

    [STAThread]
    static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        string root = Path.GetDirectoryName(AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\'));
        bool test = args.Length == 1 && args[0] == "--self-test";
        string file = Path.Combine(root, test ? "build/config-test-" + Guid.NewGuid() + ".txt" : "workstations.config");
        using (var app = new Configuration(file)) {
            if (!test) { Application.Run(app); return 0; }
            if (!app.detected || app.Valid(true)) return 1;
            for (int i = 0; i < 6; i++)
                app.slots[i].SelectedIndex = app.slots[i].Items.Count - 2 + i/3;
            app.StartPreview();
            if (!app.stop.Enabled) return 2;
            app.Running(false);
            app.SavePlan();
            using (var loaded = new Configuration(file))
                if (!loaded.Selections().SequenceEqual(app.Selections())) return 3;
            app.slots[3].SelectedItem = app.slots[3].Items.Cast<Choice>().First(c => c.Id == app.Selections()[0]);
            return app.Valid(true) ? 4 : 0;
        }
    }
}
