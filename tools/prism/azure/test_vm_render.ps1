$ErrorActionPreference = 'Stop'

Describe 'Invoke-Shards' {
    BeforeAll {
        $source = Get-Content (Join-Path $PSScriptRoot 'vm-render.ps1') -Raw
        $ast = [System.Management.Automation.Language.Parser]::ParseInput(
            $source, [ref]$null, [ref]$null)
        $task = $ast.FindAll({
            param($node)
            $node -is [System.Management.Automation.Language.StringConstantExpressionAst] -and
                $node.Value.StartsWith('$root = ''C:\prism''')
        }, $true)[0].Value
        $start = $task.IndexOf('function Invoke-Shards')
        $end = $task.IndexOf("`r`n`r`n`$generate =", $start)
        Invoke-Expression $task.Substring($start, $end - $start)

        $script:config = @{ start = 7; end = 8; processes = 1 }
        $script:root = 'C:\prism'
        $script:python = 'python.exe'
        function Write-Log {}
        function Send-Train {}
    }

    It 'throws after four attempts when a shard never produces output' {
        Mock Write-Log {}
        Mock Test-Path { $false }
        Mock Start-Sleep {}
        Mock Get-Date { [datetime]::new(2026, 1, 1) }
        Mock Start-Process {
            [pscustomobject]@{ HasExited = $true }
        }
        Mock Send-Train {}

        { Invoke-Shards 'render' @('worker.py') 'C:\missing' 1 0 } |
            Should -Throw 'render failed for shards 7 after four attempts'
        Should -Invoke Start-Process -Times 4 -Exactly
        Should -Invoke Send-Train -Times 0 -Exactly
    }
}
