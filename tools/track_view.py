"""Draw a track's collision surface outside the game.

    py -3 tools\\track_view.py <Track.kdt or folder of them> <out folder>

For each track this writes <name>.png, a map seen from above, and <name>.html,
a 3D view that opens in any web browser (drag to turn, wheel to zoom, right
drag to move). The output is made from game data: keep it out of the repo.
Format notes: docs\\track-format.md.
"""
import base64
import struct
import sys
import zlib
from array import array
from pathlib import Path

# surface type (the order of Setup/Materials.xml, from 0) -> colour
COLOURS = {1: (150, 150, 160), 2: (200, 90, 80), 3: (120, 130, 190), 4: (170, 200, 220), 5: (150, 110, 70),
           6: (170, 130, 90), 7: (130, 90, 60), 8: (170, 170, 160), 9: (110, 150, 80), 10: (214, 184, 128),
           11: (176, 144, 96), 12: (200, 160, 100), 13: (110, 90, 60), 14: (90, 75, 50), 15: (80, 65, 45),
           16: (235, 240, 245), 17: (210, 225, 240), 18: (190, 210, 230), 19: (140, 200, 240),
           20: (80, 140, 200), 21: (230, 200, 70), 22: (140, 130, 120), 23: (190, 120, 190), 24: (200, 160, 60),
           25: (160, 150, 140), 26: (60, 100, 180), 27: (100, 170, 210)}


def meet(a, b, c):
    """The point where three planes (nx, ny, nz, d) cross, or None."""
    def cross(u, v):
        return (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
    bc, ca, ab = cross(b, c), cross(c, a), cross(a, b)
    det = a[0] * bc[0] + a[1] * bc[1] + a[2] * bc[2]
    if abs(det) < 1e-9:
        return None
    return tuple(-(a[3] * bc[k] + b[3] * ca[k] + c[3] * ab[k]) / det for k in range(3))


def triangles(path):
    """Yield (corners, normal, type) for each triangle in a .kdt file."""
    data = Path(path).read_bytes()
    count = struct.unpack_from("<I", data)[0]
    if 4 + 92 * count > len(data):
        raise ValueError("not a track collision file")
    for i in range(count):
        f = struct.unpack_from("<16f", data, 4 + 92 * i)
        face, e1, e2, e3 = f[0:4], f[4:8], f[8:12], f[12:16]
        corners = (meet(face, e1, e2), meet(face, e1, e3), meet(face, e2, e3))
        if None not in corners:
            yield corners, face[:3], struct.unpack_from("<I", data, 4 + 92 * i + 88)[0]


def shade(normal, kind):
    light = 0.55 + 0.45 * max(0.0, normal[0] * 0.45 + abs(normal[1]) * 0.8 + normal[2] * 0.35)
    return bytes(min(255, int(c * light)) for c in COLOURS.get(kind, (255, 0, 255)))


def write_png(path, width, height, pixels):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    raw = b"".join(b"\0" + bytes(pixels[y * width * 3:(y + 1) * width * 3]) for y in range(height))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n"
                           + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def top_view(mesh, path, size=1400):
    xs = [p[0] for t in mesh for p in t[0]]
    zs = [p[2] for t in mesh for p in t[0]]
    left, top = min(xs), max(zs)
    scale = (size - 20) / max(max(xs) - left, top - min(zs))
    width = int((max(xs) - left) * scale) + 20
    height = int((top - min(zs)) * scale) + 20
    pixels = bytearray(bytes((24, 26, 30)) * (width * height))
    highest = array("f", [-1e30]) * (width * height)
    for corners, normal, kind in mesh:
        p = [(10 + (c[0] - left) * scale, 10 + (top - c[2]) * scale, c[1]) for c in corners]
        area = (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[2][0] - p[0][0]) * (p[1][1] - p[0][1])
        if abs(area) < 1e-6:
            continue
        colour = shade(normal, kind)
        for y in range(max(0, int(min(q[1] for q in p))), min(height, int(max(q[1] for q in p)) + 1)):
            for x in range(max(0, int(min(q[0] for q in p))), min(width, int(max(q[0] for q in p)) + 1)):
                u = ((p[1][0] - x - 0.5) * (p[2][1] - y - 0.5) - (p[2][0] - x - 0.5) * (p[1][1] - y - 0.5)) / area
                v = ((p[2][0] - x - 0.5) * (p[0][1] - y - 0.5) - (p[0][0] - x - 0.5) * (p[2][1] - y - 0.5)) / area
                if u < -0.001 or v < -0.001 or u + v > 1.001:
                    continue
                h = u * p[0][2] + v * p[1][2] + (1 - u - v) * p[2][2]
                at = y * width + x
                if h > highest[at]:
                    highest[at] = h
                    pixels[at * 3:at * 3 + 3] = colour
    write_png(path, width, height, pixels)


PAGE = """<!DOCTYPE html>
<meta charset="utf-8"><title>__NAME__</title>
<style>html,body{margin:0;height:100%;background:#181a1e;color:#ddd;font:14px sans-serif}
canvas{width:100%;height:100%;display:block}p{position:fixed;left:12px;top:0}</style>
<canvas></canvas><p>__NAME__: __COUNT__ triangles. Drag to turn, wheel to zoom, right drag to move.</p>
<script>
const bytes=s=>Uint8Array.from(atob(s),c=>c.charCodeAt(0));
const pos=new Float32Array(bytes("__POS__").buffer), col=bytes("__COL__");
const cv=document.querySelector("canvas"), gl=cv.getContext("webgl",{antialias:true});
function shader(type,src){const s=gl.createShader(type);gl.shaderSource(s,src);gl.compileShader(s);return s}
const pr=gl.createProgram();
gl.attachShader(pr,shader(gl.VERTEX_SHADER,`attribute vec3 p,c;varying vec3 v;uniform vec3 at;
uniform vec4 turn;uniform vec2 lens;
void main(){vec3 q=p-at;q=vec3(turn.x*q.x+turn.y*q.z,q.y,-turn.y*q.x+turn.x*q.z);
q=vec3(q.x,turn.z*q.y-turn.w*q.z,turn.w*q.y+turn.z*q.z);q.z+=lens.y;v=c;
gl_Position=vec4(q.x*1.8/lens.x,q.y*1.8,q.z*1.0002-2.0,q.z);}`));
gl.attachShader(pr,shader(gl.FRAGMENT_SHADER,
"precision mediump float;varying vec3 v;void main(){gl_FragColor=vec4(v,1.0);}"));
gl.linkProgram(pr);gl.useProgram(pr);gl.enable(gl.DEPTH_TEST);
function feed(name,data,type,norm){const b=gl.createBuffer(),i=gl.getAttribLocation(pr,name);
gl.bindBuffer(gl.ARRAY_BUFFER,b);gl.bufferData(gl.ARRAY_BUFFER,data,gl.STATIC_DRAW);
gl.enableVertexAttribArray(i);gl.vertexAttribPointer(i,3,type,norm,0,0)}
feed("p",pos,gl.FLOAT,false);feed("c",col,gl.UNSIGNED_BYTE,true);
let yaw=0.6,pitch=0.7,far=__FAR__,at=[0,0,0];
function draw(){cv.width=cv.clientWidth*devicePixelRatio;cv.height=cv.clientHeight*devicePixelRatio;
gl.viewport(0,0,cv.width,cv.height);gl.clearColor(.095,.1,.118,1);gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
gl.uniform3fv(gl.getUniformLocation(pr,"at"),at);
gl.uniform4f(gl.getUniformLocation(pr,"turn"),Math.cos(yaw),Math.sin(yaw),Math.cos(pitch),-Math.sin(pitch));
gl.uniform2f(gl.getUniformLocation(pr,"lens"),cv.width/cv.height,far);
gl.drawArrays(gl.TRIANGLES,0,pos.length/3)}
let held=null;cv.onpointerdown=e=>{held=[e.clientX,e.clientY,e.button];cv.setPointerCapture(e.pointerId)};
cv.onpointerup=()=>held=null;cv.oncontextmenu=e=>e.preventDefault();
cv.onpointermove=e=>{if(!held)return;const dx=e.clientX-held[0],dy=e.clientY-held[1];
held=[e.clientX,e.clientY,held[2]];
if(held[2]===2){const k=far/900;at[0]-=(Math.cos(yaw)*dx+Math.sin(yaw)*dy)*k;at[2]-=(Math.sin(yaw)*dx-Math.cos(yaw)*dy)*k}
else{yaw+=dx*0.006;pitch=Math.min(1.55,Math.max(-0.2,pitch+dy*0.006))}draw()};
cv.onwheel=e=>{far*=Math.exp(e.deltaY*0.001);draw()};onresize=draw;draw();
</script>
"""


def view_3d(mesh, name, path):
    centre = [(min(p[k] for t in mesh for p in t[0]) + max(p[k] for t in mesh for p in t[0])) / 2
              for k in range(3)]
    span = max(p[0] for t in mesh for p in t[0]) - min(p[0] for t in mesh for p in t[0])
    positions, colours = array("f"), bytearray()
    for corners, normal, kind in mesh:
        colour = shade(normal, kind)
        for p in corners:
            # the game is left-handed with Y up; keep that on screen
            positions.extend((p[0] - centre[0], p[1] - centre[1], p[2] - centre[2]))
            colours += colour
    page = (PAGE.replace("__NAME__", name).replace("__COUNT__", f"{len(mesh):,}")
            .replace("__FAR__", f"{span * 1.1:.0f}")
            .replace("__POS__", base64.b64encode(positions.tobytes()).decode())
            .replace("__COL__", base64.b64encode(bytes(colours)).decode()))
    Path(path).write_text(page, encoding="utf-8")


def main(source, out):
    out.mkdir(parents=True, exist_ok=True)
    for path in sorted(source.rglob("*.kdt")) if source.is_dir() else [source]:
        mesh = list(triangles(path))
        top_view(mesh, out / f"{path.stem}.png")
        view_3d(mesh, path.stem, out / f"{path.stem}.html")
        print(f"{path.stem}: {len(mesh)} triangles")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(Path(sys.argv[1]), Path(sys.argv[2]))
