param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [Parameter(Mandatory=$true)][string]$RunName,
    [Parameter(Mandatory=$true)][ValidateSet('Quest_0001','Quest_0002','Quest_0003','Quest_Janyeol_Hard','Quest_Janhyang_Hard','Quest_Heukgwan_Hard')][string]$Quest,
    [ValidateSet('Check','Video','SideVideo','ArcCheck','GroundCheck','LandingCheck','Regression','Matrix','InputCheck')][string]$Mode='Check',
    [int]$Width=1920, [int]$Height=1080, [switch]$EnableAudio, [switch]$RecordLanding, [switch]$TakeoffDetail
)
$report=Join-Path $OutputRoot $RunName
if($Mode -eq 'GroundCheck' -and $Quest -notin @('Quest_0001','Quest_Janyeol_Hard')){throw 'GroundCheck measures the four Janyeol paws.'}
if($Mode -eq 'LandingCheck' -and $Quest -notin @('Quest_0003','Quest_Heukgwan_Hard')){throw 'LandingCheck requires a Heukgwan quest.'}
if($Mode -eq 'InputCheck' -and $Quest -notin @('Quest_0003','Quest_Heukgwan_Hard')){throw 'InputCheck requires a proximity-triggered Heukgwan quest.'}
if($RecordLanding -and $Mode -notin @('LandingCheck','SideVideo')){throw 'RecordLanding requires LandingCheck or SideVideo.'}
if($TakeoffDetail -and $Mode -ne 'SideVideo'){throw 'TakeoffDetail requires the SideVideo observer.'}
if(Test-Path -LiteralPath $report){throw "Choose a new RunName; preserving $report"}
New-Item -ItemType Directory -Path $report -ErrorAction Stop | Out-Null
$arguments=@('D:/Unproject/knight/knight.uproject','/Game/Knight/Maps/L_MainMenu','-game','-RenderOffscreen','-unattended','-nop4','-nosound','-windowed','-ForceRes',"-ResX=$Width","-ResY=$Height", "-UserDir=$OutputRoot/BossIntroTest",'-KnightSaveTestNamespace=BossIntroTestA',"-BossIntroOut=$report",('-ExecCmds="r.SetRes '+$Width+'x'+$Height+'w,knight.BossIntroCheck '+$Quest+' '+$Mode+'"'),"-abslog=$report/Runtime.log")
if($EnableAudio -or $RecordLanding -or $Mode -eq 'LandingCheck'){$arguments=@($arguments | Where-Object {$_ -ne '-nosound'})+'-BossIntroAudio'}
if($RecordLanding){$arguments+=@('-KnightLandingRecord','-ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0')}
if($TakeoffDetail){$arguments+='-BossIntroLaunchDetail'}
$arguments | Set-Content "$report/Arguments.txt"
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
