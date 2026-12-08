// 탁송체크 (C# WinForms, .NET Framework 4.8)
// WorkTool 탁송체크(dispatch.js) 규칙을 그대로 옮긴 Windows 프로그램이에요.
using System;
using System.Windows.Forms;

namespace DeliveryCheck
{
    static class Program
    {
        [STAThread]
        static int Main(string[] args)
        {
            if (args.Length >= 3 && args[0] == "--selftest") return SelfTest.Run(args[1], args[2]);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.ThreadException += (s, e) =>
                MessageBox.Show("예상하지 못한 오류가 났어요.\r\n" + e.Exception.Message, "탁송체크", MessageBoxButtons.OK, MessageBoxIcon.Error);
            Application.Run(new MainForm());
            return 0;
        }
    }
}
