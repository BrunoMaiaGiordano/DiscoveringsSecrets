# SPDX-License-Identifier: GPL-3.0-or-later
param([Parameter(Mandatory=$true)][uint32]$Source,[Parameter(Mandatory=$true)][uint64]$SourceSize,[Parameter(Mandatory=$true)][string]$SourceSerialHex,[Parameter(Mandatory=$true)][uint32]$Target,[Parameter(Mandatory=$true)][uint64]$TargetSize,[Parameter(Mandatory=$true)][string]$TargetSerialHex)
$ErrorActionPreference='Stop'
$stage='Preflight / identity checks'
function Decode-Serial([string]$hex) {
    if($hex -notmatch '^(?:[0-9A-Fa-f]{4}){1,127}$'){throw 'Invalid device identity.'}
    return (-join $(for($i=0;$i -lt $hex.Length;$i+=4){[char][Convert]::ToUInt16($hex.Substring($i,4),16)})).Trim()
}
function Show-FormatDialog($disk,[string]$confirmation,[uint32]$sourceNumber) {
    Add-Type -AssemblyName System.Windows.Forms
    Add-Type -AssemblyName System.Drawing
    [System.Windows.Forms.Application]::EnableVisualStyles()
    $form=New-Object System.Windows.Forms.Form
    $form.Text='Discovering Secrets - Prepare destination'
    $form.ClientSize=New-Object System.Drawing.Size(630,520)
    $form.StartPosition='CenterScreen'; $form.FormBorderStyle='FixedDialog'
    $form.MaximizeBox=$false; $form.MinimizeBox=$false; $form.TopMost=$true
    $form.AutoScaleMode='Font'
    $form.Font=New-Object System.Drawing.Font('Segoe UI',9)
    function Add-Label([string]$text,[int]$x,[int]$y,[int]$w,[int]$h) {
        $l=New-Object System.Windows.Forms.Label
        $l.Text=$text; $l.SetBounds($x,$y,$w,$h); $form.Controls.Add($l)
        return $l
    }
    [void](Add-Label ("Destination: PhysicalDrive{0} - {1}`r`nCapacity: {2:N2} GiB | Layout: {3} | Existing partitions: {4}`r`nSerial: {5}`r`nProtected evidence source: PhysicalDrive{6}" -f $disk.Number,$disk.FriendlyName,($disk.Size/1GB),$disk.PartitionStyle,$disk.NumberOfPartitions,$disk.SerialNumber,$sourceNumber) 16 16 598 90)
    [void](Add-Label 'Partition table:' 16 111 140 23)
    $styleBox=New-Object System.Windows.Forms.ComboBox; $styleBox.DropDownStyle='DropDownList'; $styleBox.SetBounds(160,108,180,25); [void]$styleBox.Items.Add('GPT'); if($disk.Size -le 2199023255552){[void]$styleBox.Items.Add('MBR')}; $styleBox.SelectedIndex=0; $form.Controls.Add($styleBox)
    [void](Add-Label 'File system:' 16 144 140 23)
    $fsBox=New-Object System.Windows.Forms.ComboBox; $fsBox.DropDownStyle='DropDownList'; $fsBox.SetBounds(160,141,180,25); [void]$fsBox.Items.AddRange(@('NTFS','exFAT')); $fsBox.SelectedIndex=0; $form.Controls.Add($fsBox)
    $group=New-Object System.Windows.Forms.GroupBox; $group.Text='Format method (select one)'; $group.SetBounds(16,181,598,132); $form.Controls.Add($group)
    $quick=New-Object System.Windows.Forms.RadioButton; $quick.Text='Quick Format - recreate partition and filesystem'; $quick.SetBounds(12,24,565,26); $group.Controls.Add($quick)
    $full=New-Object System.Windows.Forms.RadioButton; $full.Text='Full Format - complete volume format'; $full.SetBounds(12,53,565,26); $group.Controls.Add($full)
    $zero=New-Object System.Windows.Forms.RadioButton; $zero.Text='Zero Fill - overwrite and verify accessible sectors, then format'; $zero.SetBounds(12,82,565,26); $group.Controls.Add($zero)
    $warn=Add-Label 'WARNING: ALL partitions and data on this destination will be destroyed. Zero Fill cannot certify erasure of remapped or inaccessible sectors. Do not disconnect devices.' 16 324 598 49
    $warn.ForeColor=[System.Drawing.Color]::DarkRed
    [void](Add-Label ('Type exactly: '+$confirmation) 16 380 598 23)
    $typed=New-Object System.Windows.Forms.TextBox; $typed.SetBounds(16,405,598,25); $form.Controls.Add($typed)
    $ok=New-Object System.Windows.Forms.Button; $ok.Text='Delete partitions and format'; $ok.SetBounds(272,463,220,34); $ok.Enabled=$false; $ok.DialogResult=[System.Windows.Forms.DialogResult]::OK; $form.Controls.Add($ok)
    $cancel=New-Object System.Windows.Forms.Button; $cancel.Text='Cancel'; $cancel.SetBounds(504,463,110,34); $cancel.DialogResult=[System.Windows.Forms.DialogResult]::Cancel; $form.Controls.Add($cancel); $form.CancelButton=$cancel
    $update={ $ok.Enabled=($typed.Text -ceq $confirmation) -and ($quick.Checked -or $full.Checked -or $zero.Checked) }.GetNewClosure()
    $typed.Add_TextChanged($update); $quick.Add_CheckedChanged($update); $full.Add_CheckedChanged($update); $zero.Add_CheckedChanged($update)
    $form.Add_Shown({[void]$typed.Focus()}.GetNewClosure())
    try {
        if($form.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK){return $null}
        if($typed.Text -cne $confirmation){return $null}
        $method=if($quick.Checked){'QUICK'}elseif($full.Checked){'FULL'}elseif($zero.Checked){'ZERO'}else{return $null}
        return @{Style=[string]$styleBox.SelectedItem; FileSystem=[string]$fsBox.SelectedItem; Method=$method}
    } finally { $form.Dispose() }
}
try {
    if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run the application as administrator.' }
    if ($Source -eq $Target) { throw 'Source and destination must be different.' }
    $es=Decode-Serial $SourceSerialHex; $et=Decode-Serial $TargetSerialHex
    if(!$es -or !$et -or $es -eq $et){throw 'Ambiguous disk serials.'}
    $s=Get-Disk -Number $Source; $d=Get-Disk -Number $Target
    if ($s.Size -ne $SourceSize -or $d.Size -ne $TargetSize -or $s.SerialNumber.Trim() -cne $es -or $d.SerialNumber.Trim() -cne $et) { throw 'Selected disk identity changed.' }
    if ([string]::IsNullOrWhiteSpace($s.UniqueId) -or [string]::IsNullOrWhiteSpace($d.UniqueId) -or $s.UniqueId -eq $d.UniqueId) { throw 'Disk identity unavailable or ambiguous.' }
    $sid=$s.UniqueId; $tid=$d.UniqueId
    $protected=@($Source)
    foreach ($path in @($PSScriptRoot,$env:SystemRoot)) {
        if ($path -notmatch '^[A-Za-z]:\\') { throw 'Cannot resolve protected volume.' }
        $item=Get-Item -LiteralPath $path -Force
        while($null -ne $item){if($item.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Protected path is a reparse point.'};$item=$item.Parent}
        $p=@(Get-Partition -DriveLetter $path.Substring(0,1)); if($p.Count -ne 1){throw 'Ambiguous protected volume.'}; $protected+= $p[0].DiskNumber
    }
    foreach($pf in @(Get-CimInstance Win32_PageFileUsage)){
        if($pf.Name -notmatch '^[A-Za-z]:\\'){throw 'Cannot resolve pagefile volume.'}
        $p=@(Get-Partition -DriveLetter $pf.Name.Substring(0,1));if($p.Count -ne 1){throw 'Ambiguous pagefile volume.'};$protected+=$p[0].DiskNumber
    }
    function Get-CheckedTarget([bool]$RequireRaw) {
        $src=@(Get-Disk -UniqueId $sid); $dst=@(Get-Disk -UniqueId $tid)
        if($src.Count -ne 1 -or $dst.Count -ne 1){throw 'Disk identity changed.'}
        $x=$dst[0]; if($src[0].Number -ne $Source -or $src[0].Size -ne $SourceSize -or $src[0].SerialNumber.Trim() -cne $es -or $x.Number -ne $Target -or $x.Size -ne $TargetSize -or $x.SerialNumber.Trim() -cne $et -or $protected -contains $x.Number -or $x.IsBoot -or $x.IsSystem -or $x.IsOffline -or $x.IsReadOnly -or $x.IsClustered -or $x.BusType -ne 'USB'){throw 'Protected disk, non-USB device, or changed identity/state.'}
        if($RequireRaw -and ($x.PartitionStyle -ne 'RAW' -or $x.NumberOfPartitions -ne 0)){throw 'Unpartitioned RAW destination required.'}
        return $x
    }
    $stage='Destination verification'
    $d=Get-CheckedTarget $false
    $d | Format-List Number,FriendlyName,SerialNumber,UniqueId,Size,PartitionStyle,BusType
    Write-Host 'WARNING: ALL destination data may be destroyed. RAW does not mean empty. Never prepare evidence media. Do not disconnect or swap devices.' -ForegroundColor Yellow
    $stage='Operator confirmation'
    # No partition or volume is removed before the dialog is accepted.
    $choice=Show-FormatDialog $d "PREPARE $Target $et" $Source
    if($null -eq $choice){Write-Host 'Cancelled. No disk changes were made.'; exit 2}
    $style=$choice.Style; $fs=$choice.FileSystem; $method=$choice.Method
    if($style -notin @('GPT','MBR') -or $fs -notin @('NTFS','exFAT') -or $method -notin @('QUICK','FULL','ZERO')){throw 'Invalid format selection.'}
    if($style -eq 'MBR' -and $TargetSize -gt 2199023255552){throw 'Use GPT for disks larger than 2 TiB.'}
    $stage='Storage capability checks'
    if(-not (Get-Command Format-Volume).Parameters.ContainsKey('Partition')){throw 'This Windows Storage module lacks Format-Volume -Partition. No disk changes were made.'}
    if($method -eq 'ZERO'){
        Write-Host 'ZERO is a logical overwrite, not firmware sanitization. It cannot verify remapped or inaccessible sectors.' -ForegroundColor Yellow
        Add-Type -Path (Join-Path $PSScriptRoot 'ZeroDestination.cs')
    }
    $d=Get-CheckedTarget $false
    if($d.PartitionStyle -ne 'RAW' -or $d.NumberOfPartitions -ne 0){
        $stage='Clear-Disk'
        Clear-Disk -InputObject $d -RemoveData -RemoveOEM -Confirm:$false -ErrorAction Stop
    }
    $d=Get-CheckedTarget $true
    if($method -eq 'ZERO'){
        $stage='Zero overwrite and readback'
        [DSZeroDestination]::Run($Target,$TargetSize,$et,[uint32]$d.LogicalSectorSize)
        $d=Get-CheckedTarget $true
    }
    $stage='Initialize-Disk'
    Initialize-Disk -InputObject $d -PartitionStyle $style -ErrorAction Stop
    $d=Get-CheckedTarget $false
    $stage='New-Partition'
    $part=New-Partition -InputObject $d -UseMaximumSize -AssignDriveLetter -ErrorAction Stop
    $d=Get-CheckedTarget $false
    $p=Get-Partition -DiskNumber $d.Number -PartitionNumber $part.PartitionNumber
    if(-not $p.DriveLetter -or $p.DiskNumber -ne $Target){throw 'New partition could not be verified.'}
    $stage='Format-Volume (verified new partition)'
    if($method -eq 'FULL'){Format-Volume -Partition $p -FileSystem $fs -NewFileSystemLabel 'EVIDENCE' -Full -Confirm:$false -ErrorAction Stop | Out-Host}
    else{Format-Volume -Partition $p -FileSystem $fs -NewFileSystemLabel 'EVIDENCE' -Confirm:$false -ErrorAction Stop | Out-Host}
    $stage='Final destination verification'
    $d=Get-CheckedTarget $false; $p=Get-Partition -DiskNumber $d.Number -PartitionNumber $part.PartitionNumber; $vol=Get-Volume -Partition $p
    if($vol.FileSystem -ine $fs){throw 'Filesystem verification failed.'}
    Write-Host "Destination ready: $($p.DriveLetter):\ Method=$method. No firmware sanitization certification."; Read-Host 'Press Enter to return'; exit 0
} catch {
    Write-Host ('FAILED STAGE: ' + $stage) -ForegroundColor Red
    Write-Host ('ERROR: ' + $_.Exception.Message) -ForegroundColor Red
    Write-Host ('ERROR ID: ' + $_.FullyQualifiedErrorId)
    Write-Host ('CATEGORY: ' + $_.CategoryInfo)
    Write-Host $_.InvocationInfo.PositionMessage
    Write-Host 'Do not retry a destructive operation until the disk state has been checked.' -ForegroundColor Yellow
    [void](Read-Host 'Record the error above, then press Enter to return')
    exit 1
}
