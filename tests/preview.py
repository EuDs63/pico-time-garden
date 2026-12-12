"""Windows offscreen GLES preview of the same Android renderer. Requires VS 2022, ANGLE, PowerShell 7."""
import ctypes as c
from pathlib import Path
import os, re, shutil, struct, subprocess, sys, zlib

root=Path(__file__).resolve().parents[1]
src=root/'src'
cache=root.parent/'.tools/native'
if not cache.is_dir(): cache=root/'.tools/native'
out=root/'build'/'preview'
subprocess.run(['pwsh','-NoProfile','-File',str(root/'fonts.ps1')],check=True)
out.mkdir(parents=True,exist_ok=True)
os.chdir(out)
def latest(path):
    return sorted(Path(path).iterdir())[-1]
vc=latest('C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC')
sdk=Path('C:/Program Files (x86)/Windows Kits/10')
version=latest(sdk/'Include').name
tools=vc/'bin/Hostx64/x64'
inc=sdk/'Include'/version
lib=sdk/'Lib'/version
os.environ['INCLUDE']=os.pathsep.join(str(p) for p in [vc/'include',inc/'ucrt',inc/'shared',inc/'um'])
os.environ['LIB']=os.pathsep.join(str(p) for p in [vc/'lib/x64',lib/'um/x64',lib/'ucrt/x64'])
os.environ['PATH']=str(tools)+os.pathsep+os.environ['PATH']
ndk=next(cache.glob('android-ndk-*/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/include'))
for name in ['GLES3/gl3.h','GLES3/gl3platform.h','KHR/khrplatform.h']:
    Path(name).parent.mkdir(exist_ok=True)
    shutil.copy(ndk/name,name)
Path('android').mkdir(exist_ok=True)
Path('android/log.h').write_text('''#pragma once
#include <cstdio>
#define ANDROID_LOG_INFO 4
#define ANDROID_LOG_ERROR 6
#define __android_log_print(level,tag,...) (std::printf(__VA_ARGS__),std::printf("\\n"))
''')
Path('android/asset_manager.h').write_text('''#pragma once
#include <cstdio>
using AAssetManager=void;
using AAsset=FILE;
constexpr int AASSET_MODE_STREAMING=0;
inline AAsset* AAssetManager_open(void*,const char* name,int){return fopen(name,"rb");}
inline int AAsset_read(AAsset* f,void* p,size_t n){return int(fread(p,1,n,f));}
inline void AAsset_close(AAsset* f){fclose(f);}
''')

shutil.copyfile(root/'tests'/'frame.cpp','frame.cpp')
files=[p for p in src.glob('*.cpp') if p.stem not in ['main','room','anchors','depth','audio']]
functions=sorted(set(re.findall(r'\bgl[A-Z]\w+(?=\()', '\n'.join(p.read_text(encoding='utf8') for p in files))))
Path('gl.def').write_text('LIBRARY libGLESv2.dll\nEXPORTS\n'+'\n'.join(functions)+'\n')
subprocess.run([tools/'lib.exe','/nologo','/def:gl.def','/machine:x64','/out:gles.lib'],check=True)
subprocess.run([tools/'cl.exe','/nologo','/EHsc','/utf-8','/std:c++17','/D_CRT_SECURE_NO_WARNINGS',
                '/O2','/I.', '/I..','/I'+str(src),'/LD','frame.cpp',*files,'gles.lib'],check=True)
angle=os.environ.get('ANGLE_DIR') or str(next(Path('D:/Microsoft VS Code').glob('*/libEGL.dll')).parent)
dll_dir=os.add_dll_directory(angle)
gl=c.WinDLL(str(Path(angle)/'libGLESv2.dll'))
egl=c.WinDLL(str(Path(angle)/'libEGL.dll'))
app=c.CDLL(str(out/'frame.dll'))
width,height=1680,1050
I,P=c.c_int,c.c_void_p
def attributes(*items):
    return (I*(len(items)+1))(*items,0x3038)
for name in ['eglGetDisplay','eglCreatePbufferSurface','eglCreateContext']:
    getattr(egl,name).restype=P
display=P(egl.eglGetDisplay(None))
assert display and egl.eglInitialize(display,None,None),hex(egl.eglGetError())
cfg=P()
num=I()
params=attributes(0x3033,1,0x3040,64,0x3021,8,0x3022,8,0x3023,8,0x3024,8,0x3025,24)
assert egl.eglChooseConfig(display,params,c.byref(cfg),1,c.byref(num)) and num.value,hex(egl.eglGetError())
surface=P(egl.eglCreatePbufferSurface(display,cfg,attributes(0x3057,width,0x3056,height)))
ctx=P(egl.eglCreateContext(display,cfg,None,attributes(0x3098,3)))
assert surface and ctx and egl.eglMakeCurrent(display,surface,surface,ctx),hex(egl.eglGetError())
gl.glGetString.restype=c.c_char_p
print(gl.glGetString(0x1F02),gl.glGetString(0x1F01))
gl.glViewport(0,0,width,height)

app.frame.argtypes=[c.c_float,c.c_float,c.c_float,c.c_int,c.c_int]
app.frame.restype=None
os.chdir(root/'assets')
def frame(seconds, angle, mode=0,index=0):
    app.frame(seconds,angle,width/height,mode,index)
    pixels=c.create_string_buffer(width*height*4)
    gl.glReadPixels(0,0,width,height,0x1908,0x1401,pixels)
    err=gl.glGetError()
    assert not err,hex(err)
    data=pixels.raw
    alpha=data[3::4]
    assert max(alpha)==255 and min(alpha)==(0 if mode==1 else 255)
    assert len(set(data[::4]))>48
    return data
def chunk(name,data):
    return struct.pack('>I',len(data))+name+data+struct.pack('>I',zlib.crc32(name+data))
def save(data,name):
    rows=b''.join(b'\0'+data[y*width*4:(y+1)*width*4] for y in reversed(range(height)))
    image=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,6,0,0,0))
    image+=chunk(b'IDAT',zlib.compress(rows,6))+chunk(b'IEND',b'')
    (root/name).write_bytes(image)
    print('Saved',name)
if len(sys.argv)>1:
    save(frame(float(sys.argv[1]),float(sys.argv[2]),int(sys.argv[3]),int(sys.argv[4])),'build/check.png')
else:
    frame(3,0,1)
    save(frame(19,7),'preview.png')
    save(frame(2,0,2),'tools.png')
    save(frame(6,31,3,0),'lotus.png')
    save(frame(11,-21,3,1),'chime.png')
    save(frame(31,23,3,2),'feather.png')
    save(frame(11,15,4,0),'sprout.png')
    save(frame(16,0,5),'garden.png')
