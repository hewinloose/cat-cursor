param([Parameter(Mandatory=$true)][string]$Sheet)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$image = [System.Drawing.Bitmap]::new($Sheet)
try {
    # exportCoats: first row, idle at 0 degrees, 320 px cells.
    if ($image.Width -ne 12*320 -or $image.Height -ne 6*320) { throw 'Expected 12 coats and 6 views' }
    # A missed ear-to-skull weld exposes the pale base even at full opacity.
    $failures = @()
    $checked = 0
    foreach ($coat in 5..11) {
        foreach ($edge in 117,204) {
            ++$checked
            $x = 320 * $coat + $edge
            $levels = foreach ($y in 129..136) {
                $c = $image.GetPixel($x,$y)
                if ($c.A -ne 255) { throw "Transparent ear root: coat $coat at $edge,$y" }
                ([int]$c.R + $c.G + $c.B) / 3.0
            }
            $peak = ($levels | Measure-Object -Maximum).Maximum
            if ($peak - [Math]::Max($levels[0],$levels[-1]) -gt 35) {
                $failures += "coat $coat at x=$edge"
            }
        }
    }
    if ($failures.Count) { throw "Pale ear root gaps: $($failures -join ', ')" }
    Write-Host "OK: $checked patterned ear roots"

    # Color signatures on the frontal idle pose, away from antialiased edges.
    function Fur([int]$coat, [int]$x, [int]$y) { $image.GetPixel(320*$coat+$x,$y) }
    # Front legs hide the rear socks in idle; the cheek hides the bib in sleep (row 5).
    if ((Fur 2 134 209).R -gt 90 -or (Fur 2 186 209).R -gt 90 -or (Fur 2 144 (4*320+206)).R -gt 90) {
        throw 'Tuxedo markings showing through the front legs or sleeping face'
    }
    if ((Fur 2 160 200).R -lt 180 -or (Fur 2 136 235).R -lt 180 -or (Fur 2 184 235).R -lt 180) {
        throw 'Missing visible tuxedo bib or front socks'
    }
    Write-Host 'OK: tuxedo bib and sock occlusion'
    if ((Fur 9 160 155).R -gt 100 -or (Fur 9 160 200).R -lt 215 -or (Fur 9 180 228).R -gt 110) {
        throw 'Siamese needs a dark mask and paws against a cream chest'
    }
    $ruddy = Fur 10 160 155
    if ($ruddy.R -lt 185 -or $ruddy.G -ge $ruddy.R-45 -or $ruddy.B -ge $ruddy.G-35) {
        throw 'Missing ruddy Abyssinian face'
    }
    if ((Fur 11 160 135).R -gt 32 -or (Fur 11 160 155).R -notin 50..95) {
        throw 'Missing black tabby stripe on charcoal fur'
    }
    Write-Host 'OK: Siamese, Abyssinian and black tabby markings'
} finally {
    $image.Dispose()
}
