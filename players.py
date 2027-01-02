"""Builds the players that games for the web and for the Quest consist of, into platforms/. Only needed after changing the engine.

    python players.py web        needs Emscripten: set EMSCRIPTEN to its folder, or have Unity's WebGL support installed
    python players.py quest      needs the Android NDK: set ANDROID_NDK_ROOT, or have Unity's Android support installed
    ... --scripts folder [--headers folder] --out folder      one that also contains the C++ scripts of a project; the editor asks for it. quest-gl and quest-vulkan make only one of the two
"""
import glob, hashlib, os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
ROOT = os.path.dirname(os.path.abspath(__file__)); os.chdir(ROOT)
UNITY = 'C:/Program Files/Unity/Hub/Editor/*/Editor/Data/PlaybackEngines/'

def find(variable, pattern):
    path = os.environ.get(variable) or (sorted(glob.glob(UNITY + pattern)) or [''])[-1]
    if not path or not os.path.isdir(path): sys.exit(f'{variable} is not set and nothing was found in Unity.')
    return path.replace('\\', '/')

ENGINE = 'Actions Assets Carving Cutting Destruction Input Pads Components Convex4D CustomShader Json Log Material Mesh4D Particles Physics4D Gizmos RenderData RendererGL Scene Script ShaderGraph VR Room Model Skeleton Animation Humanoid Sound SoundOutput Results Saves Navigation Layers RunOrder Terrain States App Net NetLink UI'.split()
SOURCES = [f'src/engine/{n}.cpp' for n in ENGINE] + ['src/game/Behaviours.cpp', 'src/editor/GameView.cpp', 'src/editor/ControlsView.cpp', 'src/player/Player.cpp', 'src/player/ImagePng.cpp']
SOURCES += ['third_party/imgui/' + n for n in ('imgui.cpp', 'imgui_draw.cpp', 'imgui_tables.cpp', 'imgui_widgets.cpp', 'backends/imgui_impl_opengl3.cpp')]
SOURCES += [p.replace('\\', '/') for p in sorted(glob.glob('third_party/lua/*.c*')) if os.path.basename(p).split('.')[0] not in ('lua', 'luac', 'onelua')]
FLAGS = ['-O3', '-std=c++17', '-fexceptions', '-DIMGUI_IMPL_OPENGL_ES3', '-Isrc', '-Ithird_party/imgui', '-Ithird_party/lua', '-Ithird_party/openxr/include', '-Wall', '-Wno-misleading-indentation', '-Wno-unused-function']

def option(name):
    return sys.argv[sys.argv.index(name) + 1].replace('\\', '/') if name in sys.argv else None
SCRIPTS, HEADERS, OUT = option('--scripts'), option('--headers'), option('--out')
def user_sources():
    return sorted(p.replace('\\', '/') for p in glob.glob(glob.escape(SCRIPTS) + '/**/*.cpp', recursive=True)) if SCRIPTS else []

def run(cmd, env=None):
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    return r.returncode, (r.stdout + r.stderr).strip()

def compile_all(cc, sources, flags, out, env):
    os.makedirs(out, exist_ok=True); headers = max(os.path.getmtime(p) for p in glob.glob('src/**/*.h', recursive=True)); stamp = hashlib.md5(' '.join(flags).encode()).hexdigest()[:8]
    if SCRIPTS: headers = max([headers] + [os.path.getmtime(p) for e in ('h', 'cpp') for p in glob.glob(glob.escape(SCRIPTS) + '/**/*.' + e, recursive=True)]) ; mine = max(os.path.getmtime(p) for p in glob.glob('src/**/*.h', recursive=True))
    def one(src):
        own = os.path.isabs(src); obj = f'{out}/{stamp}_' + (hashlib.md5(src.encode()).hexdigest() if own else src.replace('/', '_')) + '.o'
        if os.path.exists(obj) and os.path.getmtime(obj) > max(os.path.getmtime(src), headers if own else (mine if SCRIPTS else headers) if src.startswith('src') else 0): return obj, 0, ''
        code, text = run(cc + (['-x', 'c++'] if src.endswith('.c') else []) + ['-c', src, '-o', obj] + flags + (['-I' + SCRIPTS] + (['-I' + HEADERS] if HEADERS else []) if own else []), env); return obj, code, text
    with ThreadPoolExecutor(max(2, (os.cpu_count() or 4) - 2)) as pool: results = list(pool.map(one, sources))
    for _, code, text in results:
        if text: print(text)
    if any(code for _, code, _ in results): sys.exit('Compiling failed.')
    return [o for o, _, _ in results]

def web():
    base = find('EMSCRIPTEN', 'WebGLSupport/BuildTools/Emscripten'); env = dict(os.environ); config = ROOT.replace('\\', '/') + '/obj/web/config.py'; os.makedirs('obj/web/cache', exist_ok=True); os.makedirs('platforms/web', exist_ok=True)
    if os.path.isdir(base + '/llvm'):       # Unity's copy; its own configuration and cache stay untouched
        with open(config, 'w') as f: f.write(f"LLVM_ROOT = '{base}/llvm'\nBINARYEN_ROOT = '{base}/binaryen'\nNODE_JS = '{base}/node/node.exe'\n")
        env.update(EM_CONFIG=config, EM_CACHE=ROOT.replace('\\', '/') + '/obj/web/cache', EMSCRIPTEN_ROOT_PATH=base + '/emscripten'); cc = [base + '/python/python.exe', '-E', base + '/emscripten/emcc.py']
        if not os.path.exists(cc[0]): cc[0] = sys.executable
    else: cc = [sys.executable, base + '/emcc.py']
    code, text = run(cc + ['--version'], env); print(text.splitlines()[0] if text else code)
    player = (OUT or 'platforms/web') + '/player.js'; objects = compile_all(cc, SOURCES + ['src/player/Web.cpp'] + user_sources(), FLAGS + ['-msimd128'], 'obj/web', env)
    code, text = run(cc + objects + ['-O3', '-fexceptions', '-msimd128', '-sMIN_WEBGL_VERSION=2', '-sMAX_WEBGL_VERSION=2', '-sALLOW_MEMORY_GROWTH', '-sINITIAL_MEMORY=134217728', '-sSTACK_SIZE=1048576', '-sSINGLE_FILE', '-sFORCE_FILESYSTEM', '-sEXPORTED_RUNTIME_METHODS=ccall,FS', '-sENVIRONMENT=web', '-o', player], env)
    if text: print(text)
    if code: sys.exit('Linking failed.')
    print(player, os.path.getsize(player) // 1024, 'KB')

def quest(only=None):
    ndk = find('ANDROID_NDK_ROOT', 'AndroidPlayer/NDK'); tool = ndk + '/toolchains/llvm/prebuilt/' + ('windows-x86_64/bin/clang++.exe' if os.name == 'nt' else 'linux-x86_64/bin/clang++'); glue = ndk + '/sources/android/native_app_glue'; target = '--target=aarch64-linux-android29'
    os.makedirs('platforms/quest', exist_ok=True); os.makedirs('obj/quest', exist_ok=True)
    code, text = run([tool.replace('clang++', 'clang'), '-c', glue + '/android_native_app_glue.c', '-o', 'obj/quest/glue.o', target, '-fPIC', '-O2'])
    if code: sys.exit(text)
    for name, libs in ('lib4dspace.so', ['-lEGL', '-lGLESv3']), ('lib4dspace_vulkan.so', []):
        if only and only != ('gl' if libs else 'vulkan'): continue
        target_file = (OUT or 'platforms/quest') + '/' + name; sources, flags = SOURCES + ['src/vr/Session.cpp', 'src/player/Quest.cpp'] + user_sources(), FLAGS + [target, '-fPIC', '-I' + glue]
        if not libs: sources = [s.replace('RendererGL', 'RendererVK').replace('imgui_impl_opengl3', 'imgui_impl_vulkan') for s in sources] + ['src/engine/Vulkan.cpp']; flags += ['-DENGINE_VULKAN', '-DIMGUI_IMPL_VULKAN_NO_PROTOTYPES', '-Ithird_party/vulkan']
        objects = compile_all([tool], sources, flags, 'obj/quest', None)
        code, text = run([tool, target, '-shared', '-static-libstdc++', '-Wl,-soname,lib4dspace.so', '-Wl,-u,ANativeActivity_onCreate', '-Wl,--gc-sections', '-Wl,-z,max-page-size=16384', '-Wl,--no-undefined', '-s', '-o', target_file] + objects + ['obj/quest/glue.o', '-landroid', '-laaudio', '-llog', '-lm', '-ldl'] + libs)
        if text: print(text)
        if code: sys.exit('Linking failed.')
        print(target_file, os.path.getsize(target_file) // 1024, 'KB')
    if not OUT: shutil.copy('third_party/openxr/lib/arm64-v8a/libopenxr_loader.so', 'platforms/quest/')

if __name__ == '__main__':
    what = sys.argv[1:2]
    if what == ['web']: web()
    elif what == ['quest']: quest()
    elif what in (['quest-gl'], ['quest-vulkan']): quest(what[0][6:])
    else: sys.exit(__doc__)
