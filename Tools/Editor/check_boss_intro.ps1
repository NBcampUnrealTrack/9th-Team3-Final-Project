param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [Parameter(Mandatory=$true)][string]$RunName,
    [Parameter(Mandatory=$true)][ValidateSet('Quest_0001','Quest_0002','Quest_0003','Quest_Janyeol_Hard','Quest_Janhyang_Hard','Quest_Heukgwan_Hard')][string]$Quest,
    [ValidateSet('Check','Video','SideVideo','ArcCheck','GroundCheck','Regression','Matrix')][string]$Mode='Check',
    [int]$Width=1920, [int]$Height=1080, [switch]$EnableAudio
)
$report=Join-Path $OutputRoot $RunName
if($Mode -eq 'GroundCheck' -and $Quest -notin @('Quest_0001','Quest_Janyeol_Hard')){throw 'GroundCheck measures the four Janyeol paws.'}
if(Test-Path -LiteralPath $report){throw "Choose a new RunName; preserving $report"}
New-Item -ItemType Directory -Path $report -ErrorAction Stop | Out-Null
$arguments=@('D:/Unproject/knight/knight.uproject','/Game/Knight/Maps/L_MainMenu','-game','-RenderOffscreen','-unattended','-nop4','-nosound','-windowed','-ForceRes',"-ResX=$Width","-ResY=$Height", "-UserDir=$OutputRoot/BossIntroTest",'-KnightSaveTestNamespace=BossIntroTestA',"-BossIntroOut=$report",('-ExecCmds="r.SetRes '+$Width+'x'+$Height+'w,knight.BossIntroCheck '+$Quest+' '+$Mode+'"'),"-abslog=$report/Runtime.log")
$arguments | Set-Content "$report/Arguments.txt"
if($EnableAudio){$arguments=@($arguments | Where-Object {$_ -ne '-nosound'})+'-BossIntroAudio'; $arguments | Set-Content "$report/Arguments.txt"}
$process=Start-Process D:/Unreal/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe -ArgumentList $arguments -WindowStyle Hidden -PassThru
$process.Id | Set-Content "$report/Process.txt"
if(!$process.WaitForExit(900000)){
    $current=Get-CimInstance Win32_Process -Filter "ProcessId=$($process.Id)"
    if($current.CommandLine -like "*$report*"){Stop-Process -Id $process.Id}
    'TIMEOUT' | Set-Content "$report/Exit.txt"
    exit 1
}
$process.ExitCode | Set-Content "$report/Exit.txt"
$lines=Get-Content "$report/Report.txt" -ErrorAction SilentlyContinue
$lines | Select-Object -Last 8
if(!($lines -match '^COMPLETE checks=\d+ failures=0;')){exit 1}
exit $process.ExitCode
