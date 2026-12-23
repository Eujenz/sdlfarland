param([string]$cmd = "start", [string]$keys = "", [int]$wait = 0)
# Reference driver (hidden desktop DOSBox + Win95 + original FS.EXE). See docs/engine/system-ui.md "Reference driver workflow".
# Usage:  powershell -File refdrive.ps1 start | keys "TOKENS" | stop | wins
# Tokens (space separated): ENTER F10 C+F5 A+D UP ... single letters, WAIT500 (ms), and mouse tokens:
#   MV:x,y      post WM_MOUSEMOVE to window coords (x,y) (DOSBox turns the delta into guest relative motion)
#   MR:dx,dy    relative nudge
#   LD LU RD RU left/right button down/up;   LC / RC  click (down, 80 ms, up)
# C+F5 takes a DOSBox screenshot into capture\boot_NNN.png (640x480 exact emulated frame).
# $env:FARREF_DIR overrides the folder holding DOSBox-Daum.exe / ref.conf / c.img (default: this script's folder).
# Hidden-desktop driver for the reference DOSBox. Windows on desktop "farref" never show on the user's screen.
$src = @"
using System; using System.Runtime.InteropServices; using System.Text; using System.Collections.Generic;
public class HD {
  [DllImport("user32.dll",SetLastError=true)] public static extern IntPtr CreateDesktop(string n, IntPtr d, IntPtr m, int f, uint a, IntPtr s);
  [DllImport("user32.dll",SetLastError=true)] public static extern IntPtr OpenDesktop(string n, int f, bool i, uint a);
  public delegate bool EWP(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumDesktopWindows(IntPtr d, EWP f, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint c, uint t);
  [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] public struct SI { public int cb; public string r; public string desk; public string title; public int x,y,xs,ys,xc,yc,fill,flags; public short sw, r2; public IntPtr r3,i,o,e; }
  [StructLayout(LayoutKind.Sequential)] public struct PI { public IntPtr hp, ht; public int pid, tid; }
  [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] public static extern bool CreateProcess(string a, string c, IntPtr pa, IntPtr ta, bool ih, uint f, IntPtr env, string cwd, ref SI si, out PI pi);
  public static int Start(string exe, string args, string cwd) {
    IntPtr d = OpenDesktop("farref",0,false,0x10000000u);
    if (d == IntPtr.Zero) d = CreateDesktop("farref",IntPtr.Zero,IntPtr.Zero,0,0x10000000u,IntPtr.Zero);
    SI si = new SI(); si.cb = Marshal.SizeOf(si); si.desk = "farref"; PI pi;
    if (!CreateProcess(null, "\"" + exe + "\" " + args, IntPtr.Zero, IntPtr.Zero, false, 0, IntPtr.Zero, cwd, ref si, out pi)) return -Marshal.GetLastWin32Error();
    return pi.pid;
  }
  public static List<IntPtr> Wins(int pid) {
    var r = new List<IntPtr>(); IntPtr d = OpenDesktop("farref",0,false,0x10000000u);
    EnumDesktopWindows(d, (h,l) => { int p; GetWindowThreadProcessId(h, out p); if (p == pid) r.Add(h); return true; }, IntPtr.Zero);
    return r;
  }
  [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  public static string Title(IntPtr h){ var s=new StringBuilder(512); GetWindowText(h,s,512); return s.ToString(); }
  [StructLayout(LayoutKind.Sequential)] public struct GTI { public int cb, flags; public IntPtr active, focus, capture, menu, move, caret; public int l,t,r,b; }
  [DllImport("user32.dll")] public static extern bool GetGUIThreadInfo(int tid, ref GTI g);
  [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h, IntPtr p);
  public static string Cap(IntPtr h){ GTI g=new GTI(); g.cb=Marshal.SizeOf(g); int tid=GetWindowThreadProcessId(h,IntPtr.Zero); GetGUIThreadInfo(tid,ref g); return "active="+g.active+" focus="+g.focus+" capture="+g.capture+" win="+h; }
  public static string Cls(IntPtr h){ var s=new StringBuilder(256); GetClassName(h,s,256); return s.ToString(); }
  public static void Mouse(IntPtr h, uint msg, int x, int y, uint wp) { PostMessage(h, msg, (IntPtr)wp, (IntPtr)((y << 16) | (x & 0xFFFF))); }
  public static void Key(IntPtr h, uint vk, bool up) {
    uint sc = MapVirtualKey(vk,0); uint l = 1 | (sc<<16); if (up) l |= 0xC0000000u;
    if (vk==0x25||vk==0x26||vk==0x27||vk==0x28||vk==0x2D||vk==0x2E||vk==0x24||vk==0x23||vk==0x21||vk==0x22) l |= 1u<<24;
    PostMessage(h, up?0x101u:0x100u, (IntPtr)vk, (IntPtr)l);
  }
}
"@
Add-Type -TypeDefinition $src
$dir = if ($env:FARREF_DIR) { $env:FARREF_DIR } else { Split-Path -Parent $MyInvocation.MyCommand.Path }
$pidFile = Join-Path $dir "pid.txt"
if ($cmd -eq "start") {
  $env:SDL_VIDEODRIVER = "windib"
  $p = [HD]::Start((Join-Path $dir "DOSBox-Daum.exe"), "-noconsole -conf `"$(Join-Path $dir 'ref.conf')`"", $dir)
  Set-Content $pidFile $p; "pid $p"
} elseif ($cmd -eq "activate") {
  # run a helper PowerShell INSIDE the hidden desktop so it can make the DOSBox window active/focused (SDL ignores mouse otherwise)
  $p = [int](Get-Content $pidFile)
  $helper = @"
Add-Type @'
using System; using System.Runtime.InteropServices; using System.Text;
public class H2 {
  public delegate bool EWP(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EWP f, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr SetActiveWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr SetFocus(IntPtr h);
  [DllImport("user32.dll")] public static extern bool AttachThreadInput(int a, int b, bool f);
  [DllImport("kernel32.dll")] public static extern int GetCurrentThreadId();
  public static string Go(int pid) { IntPtr w = IntPtr.Zero;
    EnumWindows((h,l)=>{ int p; int t=GetWindowThreadProcessId(h,out p); var s=new StringBuilder(64); GetClassName(h,s,64); if(p==pid && s.ToString().StartsWith("SDL")) w=h; return true; }, IntPtr.Zero);
    if (w==IntPtr.Zero) return "nowin"; int q; int tid=GetWindowThreadProcessId(w,out q); int me=GetCurrentThreadId();
    AttachThreadInput(me,tid,true); bool a=SetForegroundWindow(w); IntPtr b=SetActiveWindow(w); IntPtr c=SetFocus(w); AttachThreadInput(me,tid,false); return "fg="+a+" act="+b+" focus="+c; }
}
'@
[H2]::Go($p) | Out-File -FilePath '$($dir)\activate.txt'
"@
  $enc = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($helper))
  $r = [HD]::Start("powershell.exe", "-NoProfile -EncodedCommand $enc", $dir)
  "helper pid $r (result in activate.txt)"
} elseif ($cmd -eq "wins") {
  $p = [int](Get-Content $pidFile); foreach ($h in [HD]::Wins($p)) { "$h $([HD]::Cls($h)) [$([HD]::Title($h))]" }
} elseif ($cmd -eq "keys") {
  # keys: space separated tokens; vk names like ENTER, F5, C+F5 (ctrl), A+F4 (alt), or single letters; WAIT500
  $p = [int](Get-Content $pidFile); $h = ([HD]::Wins($p) | Where-Object { [HD]::Cls($_) -like "SDL*" } | Select-Object -First 1)
  if (-not $h) { "no SDL window"; exit 1 }
  $map = @{ENTER=0x0D;ESC=0x1B;SPACE=0x20;TAB=0x09;LEFT=0x25;UP=0x26;RIGHT=0x27;DOWN=0x28;BS=0x08;CTRL=0x11;ALT=0x12;SHIFT=0x10;F1=0x70;F2=0x71;F3=0x72;F4=0x73;F5=0x74;F6=0x75;F7=0x76;F8=0x77;F9=0x78;F10=0x79;F11=0x7A;F12=0x7B;WIN=0x5B;NUMLOCK=0x90;N0=0x60;N1=0x61;N2=0x62;N3=0x63;N4=0x64;N5=0x65;N6=0x66;N7=0x67;N8=0x68;N9=0x69;NMUL=0x6A;NADD=0x6B;NSUB=0x6D;NDEC=0x6E;NDIV=0x6F;HOME=0x24;END=0x23;PGUP=0x21;PGDN=0x22}
  foreach ($t in $keys.Split(' ', [StringSplitOptions]::RemoveEmptyEntries)) {
    if ($t -like "WAIT*") { Start-Sleep -Milliseconds ([int]$t.Substring(4)); continue }
    if ($t -eq "CAP") { [HD]::Cap($h); continue }
    if ($t -eq "FOCUS") { [HD]::PostMessage($h, 0x1C, [IntPtr]1, [IntPtr]0) | Out-Null; [HD]::PostMessage($h, 0x6, [IntPtr]1, [IntPtr]0) | Out-Null; [HD]::PostMessage($h, 0x7, [IntPtr]0, [IntPtr]0) | Out-Null; Start-Sleep -Milliseconds 200; continue }
    if ($t -like "MV:*") { $c = $t.Substring(3).Split(','); $script:mx = [int]$c[0]; $script:my = [int]$c[1]; [HD]::Mouse($h, 0x200, $script:mx, $script:my, 0); Start-Sleep -Milliseconds 60; continue }
    if ($t -like "MR:*") { $c = $t.Substring(3).Split(','); $script:mx += [int]$c[0]; $script:my += [int]$c[1]; [HD]::Mouse($h, 0x200, $script:mx, $script:my, 0); Start-Sleep -Milliseconds 60; continue }
    if ($t -eq "LD") { [HD]::Mouse($h, 0x201, $script:mx, $script:my, 1); Start-Sleep -Milliseconds 60; continue }
    if ($t -eq "LU") { [HD]::Mouse($h, 0x202, $script:mx, $script:my, 0); Start-Sleep -Milliseconds 60; continue }
    if ($t -eq "RD") { [HD]::Mouse($h, 0x204, $script:mx, $script:my, 2); Start-Sleep -Milliseconds 60; continue }
    if ($t -eq "RU") { [HD]::Mouse($h, 0x205, $script:mx, $script:my, 0); Start-Sleep -Milliseconds 60; continue }
    if ($t -eq "LC") { [HD]::Mouse($h, 0x201, $script:mx, $script:my, 1); Start-Sleep -Milliseconds 80; [HD]::Mouse($h, 0x202, $script:mx, $script:my, 0); Start-Sleep -Milliseconds 150; continue }
    if ($t -eq "RC") { [HD]::Mouse($h, 0x204, $script:mx, $script:my, 2); Start-Sleep -Milliseconds 80; [HD]::Mouse($h, 0x205, $script:mx, $script:my, 0); Start-Sleep -Milliseconds 150; continue }
    $mods = @(); $k = $t
    while ($k -match '^([CAS])\+(.+)$') { $mods += @{C=0x11;A=0x12;S=0x10}[$Matches[1]]; $k = $Matches[2] }
    $vk = if ($map.ContainsKey($k)) { $map[$k] } else { [int][char]$k.ToUpper() }
    foreach ($m in $mods) { [HD]::Key($h, $m, $false); Start-Sleep -Milliseconds 40 }
    [HD]::Key($h, $vk, $false); Start-Sleep -Milliseconds 80; [HD]::Key($h, $vk, $true)
    foreach ($m in $mods) { Start-Sleep -Milliseconds 40; [HD]::Key($h, $m, $true) }
    Start-Sleep -Milliseconds 150
  }
  "sent"
} elseif ($cmd -eq "stop") {
  $p = [int](Get-Content $pidFile); Stop-Process -Id $p -Force; "stopped"
}
