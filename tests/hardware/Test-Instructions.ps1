# Checks the instructions for hardware tests: every item has every part, numbers are unique, each command block parses,
# the functions and files it names exist, and every item named in the text is written.
param([string]$Instructions)
$ErrorActionPreference = 'Stop'
if (-not $Instructions) { $Instructions = Join-Path $PSScriptRoot '../../docs/testing/CODEX_REAL_HARDWARE_VALIDATION.md' }
$file = (Resolve-Path -LiteralPath $Instructions).Path
$folder = Split-Path $file
$text = [IO.File]::ReadAllText($file)
$parts = '関連', '目的', 'これまで', '未確認', '機材・権限', '操作', 'コマンド', '期待', '合否', '証跡', '復旧', '再現性', '再検証'
$problems = New-Object Collections.Generic.List[string]

$items = [regex]::Matches($text, '(?ms)^### (HW-[A-Z]\d{2}) [^\r\n]+\r?\n(.*?)(?=^#{2,3} |\z)')
if (-not $items.Count) { throw 'No items were found.' }
$ids = @($items | ForEach-Object { $_.Groups[1].Value })
$ids | Group-Object | Where-Object Count -gt 1 | ForEach-Object { $problems.Add("$($_.Name) is used twice") }
foreach ($item in $items) {
    foreach ($part in $parts) {
        if ($item.Groups[2].Value -notmatch "(?m)^- \*\*$([regex]::Escape($part))\*\*") { $problems.Add("$($item.Groups[1].Value) has no $part") }
    }
}

# Names of commands that exist here, in the older instructions, or in Windows.
$module = Import-Module (Join-Path $PSScriptRoot 'LuardexHardware.psm1') -Force -PassThru
$known = @($module.ExportedFunctions.Keys)
$guide = [IO.File]::ReadAllText((Join-Path $folder '../windows11-check.md'))
$known += @([regex]::Matches($guide + $text, 'function ([A-Za-z]+-[A-Za-z]+)') | ForEach-Object { $_.Groups[1].Value })
$unknown = @{}
foreach ($block in [regex]::Matches($text, '(?ms)^( *)```powershell\r?\n(.*?)^ *```')) {
    $errors = $null
    # <...> stands for something the reader fills in.
    $source = $block.Groups[2].Value -replace '<[^<>\r\n]*>', 'X'
    $tree = [Management.Automation.Language.Parser]::ParseInput($source, [ref]$null, [ref]$errors)
    foreach ($e in $errors) { $problems.Add("A command does not parse: $($e.Message) at '$($e.Extent.Text)'") }
    foreach ($command in $tree.FindAll({ $args[0] -is [Management.Automation.Language.CommandAst] }, $true)) {
        $name = $command.GetCommandName()
        if ($name -match '^[A-Za-z]+-[A-Za-z]+$' -and $name -notin $known) { $unknown[$name] = $true }
    }
}
foreach ($name in $unknown.Keys) { if (-not (Get-Command $name -ErrorAction SilentlyContinue)) { $problems.Add("Unknown command: $name") } }

foreach ($link in [regex]::Matches($text, '\]\((?!https?:|#)([^)#]+)')) {
    if (-not (Test-Path -LiteralPath (Join-Path $folder $link.Groups[1].Value))) { $problems.Add("No such file: $($link.Groups[1].Value)") }
}
# Features that are not on main yet are only in the table of section 6.
$planned = @([regex]::Matches($text, '(?m)^\| (HW-W\d{2}) \|') | ForEach-Object { $_.Groups[1].Value })
[regex]::Matches($text, 'HW-[A-Z]\d{2}') | ForEach-Object Value | Sort-Object -Unique |
    Where-Object { $_ -notin $ids -and $_ -notin $planned } | ForEach-Object { $problems.Add("$_ is named but not written") }

if ($problems.Count) { $problems; throw "$($problems.Count) problem(s)." }
"$($ids.Count) items, every part present"
