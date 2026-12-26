param([Parameter(Mandatory=$true)][string]$Sheet)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$image = [System.Drawing.Bitmap]::new($Sheet)
try {
    # exportCoats: first row, idle at 0 degrees, 127 px/unit in 320 px cells.
    # A missed ear-to-skull weld exposes the pale base even at full opacity.
    $failures = @()
    foreach ($coat in 5..8) {
        foreach ($edge in 117,204) {
            $x = 320 * $coat + $edge
            $levels = foreach ($y in 129..136) {
                $c = $image.GetPixel($x,$y)
                ([int]$c.R + $c.G + $c.B) / 3.0
            }
            $peak = ($levels | Measure-Object -Maximum).Maximum
            if ($peak - [Math]::Max($levels[0],$levels[-1]) -gt 35) {
                $failures += "coat $coat at x=$edge"
            }
        }
    }
    if ($failures.Count) { throw "Pale ear root gaps: $($failures -join ', ')" }
    Write-Host 'OK: 8 patterned ear roots'
} finally {
    $image.Dispose()
}
