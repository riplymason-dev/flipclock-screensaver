# Проверка готового FlipPomodoro-Windows.exe на настоящей Windows: клавиши, мышь, цикл этапов, снимки.
param([string]$Exe, [string]$Shots)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Text; using System.Runtime.InteropServices;
public struct PT { public int X, Y; }
public struct RC { public int L, T, R, B; }
public static class W {
  [DllImport("user32", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string c, string t);
  [DllImport("user32", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32")] public static extern bool GetWindowRect(IntPtr h, out RC r);
  [DllImport("user32")] public static extern bool GetClientRect(IntPtr h, out RC r);
  [DllImport("user32", CharSet=CharSet.Unicode, EntryPoint="SendMessageW")] public static extern IntPtr SendText(IntPtr h, uint m, IntPtr w, string s);
  [DllImport("user32")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32")] public static extern bool SetProcessDPIAware();
  [DllImport("user32")] public static extern int GetWindowLong(IntPtr h, int i);
  [DllImport("user32")] public static extern bool MoveWindow(IntPtr h, int x, int y, int w, int c, bool r);
  [DllImport("user32")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32")] public static extern IntPtr WindowFromPoint(PT p);
  [DllImport("user32")] public static extern bool ClientToScreen(IntPtr h, ref PT p);
  [DllImport("user32")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int c, uint f);
  [DllImport("user32")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32")] public static extern bool IsWindowEnabled(IntPtr h);
  public static string Title(IntPtr h) { var s = new StringBuilder(99); GetWindowText(h, s, 99); return s.ToString(); }
}
'@
[void][W]::SetProcessDPIAware()
New-Item -ItemType Directory -Force $Shots | Out-Null
$key = 'HKCU:\Software\FlipClockPomodoro'
$script:h = [IntPtr]::Zero
$script:bad = 0

function Check($name, $ok, $info) { if (!$ok) { $script:bad++ }; "$(if ($ok) {'OK  '} else {'FAIL'}) $name  [$info]" }
function Start-App([string]$a) {
  Start-Process $Exe "/portable $a"
  Wait-App
}
function Wait-App {
  foreach ($i in 1..50) { Start-Sleep -Milliseconds 100; $script:h = [W]::FindWindow('FlipPomodoroWnd', [NullString]::Value); if ($h -ne 0) { break } }
  if ($h -eq 0) { throw 'окно не появилось' }
  Start-Sleep -Milliseconds 700
}
function Stop-App { [void][W]::PostMessage($h, 0x10, 0, 0); Start-Sleep -Milliseconds 800 }
function Key($k) { [void][W]::PostMessage($h, 0x100, $k, 1); [void][W]::PostMessage($h, 0x101, $k, 0xC0000001L); Start-Sleep -Milliseconds 300 }
function Rect($w) { $r = New-Object RC; [void][W]::GetWindowRect($w, [ref]$r); $r }
function Shot($name, $w) {
  $r = Rect $w; $b = New-Object Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
  $g = [Drawing.Graphics]::FromImage($b); $g.CopyFromScreen($r.L, $r.T, 0, 0, $b.Size); $b.Save("$Shots/$name.png"); $g.Dispose(); $b.Dispose()
}

Remove-Item $key -Recurse -ErrorAction Ignore
Start-App
$t = [W]::Title($h); Check 'первый запуск' ($t -eq '25:00 Работа (не начат)') $t
$r = Rect $h; $wa = [Windows.Forms.Screen]::PrimaryScreen.WorkingArea
Check 'правый нижний угол' ($wa.Right - $r.R -in 0..40 -and $wa.Bottom - $r.B -in 0..40) "$($r.L),$($r.T),$($r.R),$($r.B) из $wa"
Check 'поверх окон' (([W]::GetWindowLong($h, -20) -band 8) -ne 0) ''
Shot '1-start' $h
# щелчок мышью по «Старт»
$c = New-Object RC; [void][W]::GetClientRect($h, [ref]$c)
$u = [Math]::Min($c.R / 340, $c.B / 270)
$pt = [IntPtr]([int]($c.R / 2) -bor ([int]($c.B - 28 * $u) -shl 16))
[void][W]::PostMessage($h, 0x201, 1, $pt); [void][W]::PostMessage($h, 0x202, 0, $pt)
Start-Sleep -Milliseconds 1150; foreach ($i in 1..4) { Shot "2-flip$i" $h; Start-Sleep -Milliseconds 60 }
Start-Sleep -Seconds 1
$t = [W]::Title($h); Check 'идёт после щелчка' ($t -match '^24:5\d Работа$') $t
Key 0x20; $a = [W]::Title($h); Start-Sleep -Milliseconds 1500; $t = [W]::Title($h)
Check 'пауза держит время' ($a -eq $t -and $t -match 'пауза') $t
Key 0x4E; $t = [W]::Title($h); Check 'следующий этап' ($t -eq '05:00 Перерыв (не начат)') $t
Key 0x52; Key 0x4E; $t = [W]::Title($h); Check 'снова работа' ($t -eq '25:00 Работа (не начат)') $t

# настройки
Key 0x53; Start-Sleep -Milliseconds 500
$d = [W]::FindWindow('#32770', 'FlipPomodoro — настройки'); Check 'окно настроек' ($d -ne 0) $d
Shot '3-settings' $d
[void][W]::SendText([W]::GetDlgItem($d, 1001), 0x0C, 0, '50')
[void][W]::PostMessage($d, 0x111, 1, [W]::GetDlgItem($d, 1)); Start-Sleep -Milliseconds 500
$t = [W]::Title($h); Check 'новое время работы' ($t -eq '50:00 Работа (не начат)') $t

# весь экран и обратно
$a = Rect $h; Key 0x20; Key 0x7A; $f = Rect $h; $s = [Windows.Forms.Screen]::PrimaryScreen.Bounds
Check 'весь экран' ($f.R - $f.L -eq $s.Width -and $f.B - $f.T -eq $s.Height) "$($f.R)x$($f.B)"
Shot '4-full' $h; Start-Sleep -Milliseconds 3600; Shot '5-full-idle' $h
Key 0x1B; $b = Rect $h; Check 'обратно в окно' ("$($a.L) $($a.T) $($a.R) $($a.B)" -eq "$($b.L) $($b.T) $($b.R) $($b.B)") "$($b.L),$($b.T)"

# окно запоминает место; минимальный размер
[void][W]::MoveWindow($h, 60, 50, 100, 100, $true); Start-Sleep -Milliseconds 300; Shot '6-min' $h
[void][W]::MoveWindow($h, 60, 50, 640, 420, $true); Start-Sleep -Milliseconds 300; Shot '7-wide' $h
Stop-App; Check 'закрылось' ([W]::FindWindow('FlipPomodoroWnd', [NullString]::Value) -eq 0) ''

# цвета: код в настройках, образцы, окно выбора; старая яркость фона переходит в цвет работы
function Pixel { $p = New-Object PT; $p.X = 4; $p.Y = 4; [void][W]::ClientToScreen($h, [ref]$p)
  $b = New-Object Drawing.Bitmap 1, 1; $g = [Drawing.Graphics]::FromImage($b); $g.CopyFromScreen($p.X, $p.Y, 0, 0, $b.Size)
  $c = $b.GetPixel(0, 0); $g.Dispose(); $b.Dispose(); '{0:X2}{1:X2}{2:X2}' -f $c.R, $c.G, $c.B }
function Open-Settings { Key 0x53; Start-Sleep -Milliseconds 500; [W]::FindWindow('#32770', 'FlipPomodoro — настройки') }
function Hex($d, $id, $s) { [void][W]::SendText([W]::GetDlgItem($d, $id), 0x0C, 0, $s); Start-Sleep -Milliseconds 300 }
function Press($d, $id) { [void][W]::PostMessage([W]::GetDlgItem($d, $id), 0xF5, 0, 0); Start-Sleep -Milliseconds 700 }
Remove-ItemProperty $key WorkColor, BreakColor; Set-ItemProperty $key Background 50
Start-App; $t = Pixel; Check 'фон из прежней версии' ($t -eq '202020') $t
Key 0x4E; $t = Pixel; Check 'отдых зелёный' ($t -eq '256B4A') $t; Shot '7-rest' $h; Key 0x4E
$d = Open-Settings; Hex $d 1023 'ffe9a8'; $t = Pixel; Check 'цвет работы сразу виден' ($t -eq 'FFE9A8') $t; Shot '7-light' $h
Hex $d 1025 '#2a4'; Hex $d 1023 '12'; $t = Pixel; Check 'недописанный код не меняет цвет' ($t -eq 'FFE9A8') $t
Check '«во время отдыха» недоступно при «всегда»' (![W]::IsWindowEnabled([W]::GetDlgItem($d, 1020))) ''
Press $d 1019; Check 'и доступно без «всегда»' ([W]::IsWindowEnabled([W]::GetDlgItem($d, 1020))) ''
Shot '7-colors' $d
Press $d 1024; $p = [W]::GetForegroundWindow(); Check 'окно выбора цвета' ($p -ne $d -and $p -ne $h) ([W]::Title($p)); Shot '7-picker' $p
[void][W]::PostMessage($p, 0x111, 2, 0); Start-Sleep -Milliseconds 400
Press $d 1; $r = Get-ItemProperty $key
Check 'настройки сохранены' ($r.WorkColor -eq 0xFFE9A8 -and $r.BreakColor -eq 0x22AA44 -and $r.Topmost -eq 0 -and $r.TopmostOnBreak -eq 1 -and $r.PopUp -eq 1) ('{0:X} {1:X}' -f $r.WorkColor, $r.BreakColor)
$d = Open-Settings; Press $d 1026; Press $d 2; $t = Pixel; Check '«Отмена» возвращает цвет' ($t -eq 'FFE9A8') $t
$d = Open-Settings; Press $d 1026; Press $d 1; $t = Pixel; Check 'стандартные цвета' ($t -eq '000000') $t
Stop-App

# поверх окон: другое окно на весь экран и активно, таймер под ним
function Visible { $r = Rect $h; $p = New-Object PT; $p.X = ($r.L + $r.R) / 2; $p.Y = ($r.T + $r.B) / 2; [W]::WindowFromPoint($p) -eq $h }
function Pinned { ([W]::GetWindowLong($h, -20) -band 8) -ne 0 }
function Cover-App { [void][W]::SetForegroundWindow($cover); [void][W]::SetWindowPos($cover, 0, 0, 0, 0, 0, 3); Start-Sleep -Milliseconds 200 }
function Wait-Phase($n) { foreach ($i in 1..100) { if (([W]::Title($h) -replace '^\S+ ', '') -eq $n) { break }; Start-Sleep -Milliseconds 100 }; Start-Sleep -Milliseconds 700 }
Set-ItemProperty $key WorkMinutes 4; Set-ItemProperty $key BreakMinutes 4
Start-App '/fast'
$cp = Start-Process powershell -PassThru -WindowStyle Hidden '-NoProfile -Command "Add-Type -A System.Windows.Forms; $f = New-Object Windows.Forms.Form; $f.Text = ''Cover''; $f.WindowState = ''Maximized''; [void]$f.ShowDialog()"'
$cover = [IntPtr]::Zero
foreach ($i in 1..100) { Start-Sleep -Milliseconds 100; $cover = [W]::FindWindow([NullString]::Value, 'Cover'); if ($cover -ne 0) { break } }
[void][W]::ShowWindow($cover, 3); Start-Sleep -Milliseconds 500; Cover-App
Check 'в работе таймер под другим окном' (!(Visible) -and !(Pinned)) ([W]::Title([W]::GetForegroundWindow()))
Key 0x20; Wait-Phase 'Перерыв'
Check 'отдых: вышел вперёд и закреплён' ((Visible) -and (Pinned)) (Pixel)
Check 'фокус остался у другого окна' ([W]::GetForegroundWindow() -eq $cover) ([W]::Title([W]::GetForegroundWindow()))
Cover-App; Check 'в отдыхе не закрывается' (Visible) ''
Key 0x54; Cover-App; Check 'кнопка открепляет на этот перерыв' (!(Visible)) ''
Wait-Phase 'Работа'; Check 'работа: вышел вперёд, но не закреплён' ((Visible) -and !(Pinned)) (Pixel)
Cover-App; Check 'в работе закрывается другим окном' (!(Visible)) ''
[void][W]::ShowWindow($h, 7); Start-Sleep -Milliseconds 200; $a = [W]::IsIconic($h)
Wait-Phase 'Перерыв'; Check 'разворачивается из свёрнутого' ($a -and (Visible) -and (Pinned) -and [W]::GetForegroundWindow() -eq $cover) (Pixel)
Stop-App
Set-ItemProperty $key TopmostOnBreak 0; Set-ItemProperty $key PopUp 0
Start-App '/fast'; Cover-App; Key 0x20; Wait-Phase 'Перерыв'
Check 'с выключенными опциями остаётся сзади' (!(Visible) -and !(Pinned)) ''
Stop-App; Stop-Process $cp -ErrorAction Ignore
Set-ItemProperty $key Topmost 1; Set-ItemProperty $key TopmostOnBreak 1; Set-ItemProperty $key PopUp 1

# полный круг в ускоренном режиме: 3/2/4 «минуты» = секунды
Set-ItemProperty $key WorkMinutes 3; Set-ItemProperty $key BreakMinutes 2; Set-ItemProperty $key LongBreakMinutes 4
Start-App '/fast'
$b = Rect $h; Check 'помнит место' ($b.L -eq 60 -and $b.T -eq 50 -and $b.R -eq 700) "$($b.L),$($b.T),$($b.R)"
Start-Process $Exe '/portable'; Start-Sleep -Milliseconds 700
Check 'второй запуск не создаёт копию' (@(Get-Process FlipPomodoro*).Count -eq 1) ''
Key 0x20
$seq = @(); $w = [Diagnostics.Stopwatch]::StartNew()
while ($w.Elapsed.TotalSeconds -lt 24) {
  $n = [W]::Title($h) -replace '^\S+ ', ''
  if (!$seq.Count -or $seq[-1] -ne $n) { $seq += $n; if ($n -eq 'Длинный перерыв') { Start-Sleep -Milliseconds 700; Shot '8-long' $h } }
  Start-Sleep -Milliseconds 100
}
$t = $seq -join ' > '
Check 'круг этапов' ($t -eq 'Работа > Перерыв > Работа > Перерыв > Работа > Перерыв > Работа > Длинный перерыв > Работа') $t
Shot '9-new-round' $h
Stop-App

# установка: копия с пометкой «из интернета», как после скачивания и распаковки
$dl = Join-Path $env:TEMP 'Проверка загрузки'; New-Item -ItemType Directory -Force $dl | Out-Null
$src = Join-Path $dl 'FlipPomodoro для Windows.exe'; Copy-Item $Exe $src
Set-Content $src -Stream Zone.Identifier "[ZoneTransfer]`r`nZoneId=3"
$dir = "$env:LOCALAPPDATA\Programs\FlipPomodoro"; $inst = "$dir\FlipPomodoro.exe"
$desk = Join-Path ([Environment]::GetFolderPath('Desktop')) 'FlipPomodoro.lnk'
$menu = Join-Path ([Environment]::GetFolderPath('Programs')) 'FlipPomodoro.lnk'
function Run-Downloaded { $i = [Diagnostics.ProcessStartInfo]::new($src); $i.UseShellExecute = $false; [void][Diagnostics.Process]::Start($i) }
function Ask-Dialog { foreach ($i in 1..50) { Start-Sleep -Milliseconds 100; $d = [W]::FindWindow('#32770', 'FlipPomodoro'); if ($d -ne 0) { break } }; Start-Sleep -Milliseconds 500; $d }
function Running { (Get-Process FlipPomodoro* | Select-Object -First 1).Path }

Run-Downloaded; $d = Ask-Dialog; Check 'предлагает установку' ($d -ne 0) $d; Shot '10-install' $d
[void][W]::PostMessage($d, 0x466, 102, 0); Wait-App
Check 'запуск без установки' ((Running) -eq $src -and !(Test-Path $inst)) (Running)
Stop-App
Run-Downloaded; $d = Ask-Dialog; [void][W]::PostMessage($d, 0x466, 101, 0); Wait-App
Check 'работает установленная копия' ((Running) -eq $inst) (Running)
Check 'файл тот же' ((Get-FileHash $inst).Hash -eq (Get-FileHash $Exe).Hash) ''
Check 'нет пометки «из интернета»' (!(Get-Item $inst -Stream Zone.Identifier -ErrorAction Ignore)) ''
$sh = New-Object -ComObject WScript.Shell
foreach ($l in $desk, $menu) { Check 'иконка' ((Test-Path $l) -and $sh.CreateShortcut($l).TargetPath -eq $inst) $l }
Stop-App
Remove-Item $dl -Recurse
Start-Process $desk; Wait-App; Check 'запуск с иконки без вопросов' ((Running) -eq $inst) (Running)

# новая версия поверх запущенной старой: ставится без вопроса
New-Item -ItemType Directory -Force $dl | Out-Null; Copy-Item $Exe $src
Stop-App; Add-Content $inst 'old'; Start-Process $desk; Wait-App; $old = (Get-Process FlipPomodoro*).Id
Run-Downloaded; Start-Sleep -Seconds 3; Wait-App
Check 'обновление' ((Get-FileHash $inst).Hash -eq (Get-FileHash $Exe).Hash -and (Running) -eq $inst -and (Get-Process FlipPomodoro*).Id -ne $old) (Running)

$un = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\FlipPomodoro'
Check 'есть в списке программ' ((Get-ItemProperty $un).UninstallString -eq "`"$inst`" /uninstall") ''
Start-Process $inst '/uninstall /quiet'; Start-Sleep -Seconds 6
Check 'удаление' (!(Test-Path $dir) -and !(Test-Path $desk) -and !(Test-Path $menu) -and !(Test-Path $un) -and !(Test-Path $key)) ''
Remove-Item $dl -Recurse
if ($bad) { "Ошибок: $bad"; exit 1 }
'Всё прошло'
