# Multiplayer smoke test: one headless listen-less dedicated server + N headless clients (all real UE processes, real sockets).
# Measures what is actually observed in the server log. This is a CONNECTION smoke test, not a load test.
# Usage: powershell -File Tools\Tests\Run-NetSmoke.ps1 [-Clients 3] [-Seconds 25]
param(
	[int]$Clients = 3,
	[int]$Seconds = 25,
	[int]$Port = 7777,
	[string]$Engine = "C:\Program Files\Epic Games\UE_5.8"
)

$project = Resolve-Path (Join-Path $PSScriptRoot "..\..\CONTACT.uproject")
$exe = "$Engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$logDir = Join-Path $env:TEMP "contact_net"
Remove-Item $logDir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $logDir | Out-Null

$common = @("`"$project`"", "-nullrhi", "-nosound", "-unattended", "-NoSplash", "-nopause", "-log")
$procs = @()

$server = Start-Process $exe -PassThru -WindowStyle Hidden -ArgumentList ($common + @("/Game/Maps/L_TestRange", "-server", "-port=$Port", "-ContactAdminToken=smoketoken", "-ContactAdminPort=7791", "-ContactRecordReplay=smokereplay", "-abslog=`"$logDir\server.log`""))
$procs += $server
$deadline = (Get-Date).AddSeconds(90)
while ((Get-Date) -lt $deadline) {
	Start-Sleep -Seconds 1
	if ((Test-Path "$logDir\server.log") -and (Select-String -Path "$logDir\server.log" -Pattern "Game Engine Initialized|LogInit: Display: Game Engine Initialized" -Quiet)) { break }
}
Start-Sleep -Seconds 3

for ($i = 1; $i -le $Clients; $i++) {
	$c = Start-Process $exe -PassThru -WindowStyle Hidden -ArgumentList ($common + @("127.0.0.1:$Port", "-game", "-abslog=`"$logDir\client$i.log`""))
	$procs += $c
	Start-Sleep -Seconds 2
}

Start-Sleep -Seconds $Seconds

# Operator console: authenticate and ask the live server who is connected.
try {
	$tcp = New-Object System.Net.Sockets.TcpClient("127.0.0.1", 7791)
	$stream = $tcp.GetStream(); $w = New-Object System.IO.StreamWriter($stream); $r = New-Object System.IO.StreamReader($stream)
	$w.AutoFlush = $true; $stream.ReadTimeout = 5000
	$w.WriteLine("AUTH smoketoken"); $authReply = $r.ReadLine()
	$w.WriteLine("status"); $statusReply = $r.ReadLine()
	"admin auth: $authReply"
	"admin status: $statusReply"
	$tcp.Close()
} catch { "admin console: FAILED $_" }

$serverLog = Get-Content "$logDir\server.log" -ErrorAction SilentlyContinue
"---- server log: connection / population lines ----"
$serverLog | Select-String -Pattern "Replay recording|Admin console|Join succeeded|POPULATION|PARTICIPATION|zero-bot|Login request|Client netspeed" | ForEach-Object { $_.Line }
$joins = ($serverLog | Select-String -Pattern "Join succeeded").Count
$violations = ($serverLog | Select-String -Pattern "PARTICIPATION VIOLATION").Count
for ($i = 1; $i -le $Clients; $i++) {
	$cl = Get-Content "$logDir\client$i.log" -ErrorAction SilentlyContinue
	$connected = [bool]($cl | Select-String -Pattern "Welcomed by server|Join request|Bringing World .* up for play")
	$pop = ($cl | Select-String -Pattern "POPULATION \[client view\]" | Select-Object -Last 1).Line
	"client $i connected=$connected | last client-side population: $pop"
}
"RESULT: requested=$Clients joined=$joins participationViolations=$violations"

foreach ($p in $procs) { if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } }
