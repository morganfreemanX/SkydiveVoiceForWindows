Add-Type -AssemblyName System.Drawing
New-Item -ItemType Directory -Force assets | Out-Null
$pngs=@()
foreach($n in 16,24,32,48,64,150,256,44,50) {
  $image = [Drawing.Bitmap]::new($n,$n)
  $g = [Drawing.Graphics]::FromImage($image)
  $g.SmoothingMode='AntiAlias'
  $g.ScaleTransform($n/64.0,$n/64.0)
  $path=[Drawing.Drawing2D.GraphicsPath]::new()
  foreach($a in @(@(2,2,180),@(34,2,270),@(34,34,0),@(2,34,90))) { $path.AddArc($a[0],$a[1],28,28,$a[2],90) }
  $path.CloseFigure()
  $brush=[Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Rectangle]::new(0,0,64,64),[Drawing.Color]::FromArgb(24,156,145),[Drawing.Color]::FromArgb(12,66,91),45.0)
  $g.FillPath($brush,$path)
  $pen=[Drawing.Pen]::new([Drawing.Color]::White,5.2)
  $pen.StartCap='Round';$pen.EndCap='Round'
  $x=14
  foreach($h in 5,12,19,10,4){ $g.DrawLine($pen,$x,(32-$h),$x,(32+$h)); $x+=9 }
  $mem=[IO.MemoryStream]::new()
  $image.Save($mem,[Drawing.Imaging.ImageFormat]::Png)
  if($n -in 44,50,150) { [IO.File]::WriteAllBytes("$PWD\assets\logo$n.png",$mem.ToArray()) }
  else { $pngs+=@{size=$n;bytes=$mem.ToArray()} }
  $g.Dispose();$image.Dispose();$mem.Dispose();$pen.Dispose();$path.Dispose();$brush.Dispose()
}
$writer=[IO.BinaryWriter]::new([IO.File]::Create("$PWD\assets\app.ico"))
$writer.Write([uint16]0);$writer.Write([uint16]1);$writer.Write([uint16]$pngs.Count)
$offset=6+16*$pngs.Count
foreach($pic in $pngs){
  $writer.Write([byte]($pic.size%256));$writer.Write([byte]($pic.size%256))
  $writer.Write([uint16]0);$writer.Write([uint16]1);$writer.Write([uint16]32)
  $writer.Write([int]$pic.bytes.Length);$writer.Write([int]$offset)
  $offset+=$pic.bytes.Length
}
foreach($pic in $pngs){$writer.Write([byte[]]$pic.bytes)}
$writer.Dispose()
