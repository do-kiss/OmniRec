// Rasterize the OmniRec mark for libnx and the 4-bit Ultrahand renderer.
// All coordinates are in the supplied 152-point artwork.
import AppKit
let size = 256
let bmp = NSBitmapImageRep(bitmapDataPlanes:nil,pixelsWide:size,pixelsHigh:size,bitsPerSample:8,samplesPerPixel:3,hasAlpha:false,isPlanar:false,colorSpaceName:.deviceRGB,bytesPerRow:size*3,bitsPerPixel:24)!
func pixel(_ x:Int,_ y:Int,_ width:Int)->[Int] {
    var a=0,b=0
    for iy in 0..<6 {
        for ix in 0..<6 {
            let dx=(Double(x)+(Double(ix)+0.5)/6)*152/Double(width)-76
            let dy=(Double(y)+(Double(iy)+0.5)/6)*152/Double(width)-76
            let radius=hypot(dx,dy)
            if hypot(max(abs(dx)-39,0),max(abs(dy)-39,0))>37 {continue}
            a+=1
            let angle=atan2(dx,-dy)
            if radius<30.4 || (radius>=45.6 && radius<53.1 && (angle<0.12 || angle>0.78)) { b+=1 }
        }
    }
    return zip([21,24,28],[255,56,74]).map { a>0 ? ($0*(a-b)+$1*b)/a : 0 }+[a]
}
for y in 0..<size {
    for x in 0..<size {
        let c=pixel(x,y,size)
        for k in 0..<3 {
            bmp.bitmapData![(y*size+x)*3+k]=UInt8((c[k]*c[3]+250*(36-c[3]))/36)
        }
    }
}
try bmp.representation(using:.jpeg,properties:[.compressionFactor:0.98])!.write(to:URL(fileURLWithPath:"overlay/icon.jpg"))
let w=52
var header="#pragma once\nstatic constexpr unsigned short Icon[52][52]={\n"
for y in 0..<w {
    header+="{"
    for x in 0..<w {
        let c=pixel(x,y,w)
        let a=(c[3]*15+18)/36
        let rgb=((c[0]+8)/17) | (((c[1]+8)/17)<<4) | (((c[2]+8)/17)<<8)
        header+=String(rgb | (a<<12))+","
    }
    header+="},\n"
}
try (header+"};\n").write(toFile:"overlay/source/icon.hpp",atomically:true,encoding:.utf8)
