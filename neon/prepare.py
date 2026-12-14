"""Adapt a working copy of the pinned Lightsynth Neon sources for Linux."""
from pathlib import Path
import shutil
import sys

out = Path(sys.argv[1])
out.mkdir(exist_ok=True, parents=True)


def splice(src, first, after, body):
    i = src.index(first)
    return src[:i] + body + src[src.index(after, i):]


rt = Path("src/lite_runtime.cpp").read_text()
rt = splice(rt, "#include <immintrin.h>", "extern const rex", """#include <sys/mman.h>
#include <stdexcept>

""")
rt = splice(rt, "std::filesystem::path ExeDir", "uint32_t Load32", """bool Commit(uint32_t address, uint32_t size) {
  return uint64_t(address) + size <= (1ull << 32);
}

""")
rt = splice(rt, "  if (REXCVAR_GET(neon_exit_after)", "struct Option", """  throw std::runtime_error(text);
}

std::mutex g_log_mutex;
FILE* g_log = stderr;

""")
rt = splice(rt, "  FILE* f = LogFile", "}  // namespace neon_lite", r'''  std::fprintf(stderr, "neon [%s] %.*s\n", names[int(level)], int(text.size()), text.data());
}

''')
rt = splice(rt, "  static const double scale", "std::recursive_mutex&", """  using namespace std::chrono;
  return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count() / 20;
}

""")
rt = splice(rt, "  g_base = static_cast<uint8_t*>(VirtualAlloc", ' return "no address space', """  g_base = static_cast<uint8_t*>(mmap(nullptr, 1ull << 32, PROT_READ | PROT_WRITE,
                                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (g_base == MAP_FAILED)""")
rt = rt.replace("_byteswap_ulong", "__builtin_bswap32").replace("_byteswap_ushort", "__builtin_bswap16")
rt = splice(rt, "void Start(PPCFunc*", "}  // namespace neon_lite", """void Start(PPCFunc* entry) {
  static PPCContext ctx{};
  ctx.fpscr.InitHost();
  ctx.r1.u64 = kStackBase + kStackSize - 0x100;
  ctx.r13.u64 = kPcr;
  entry(ctx, g_base);
}

""")
rt = splice(rt, "void Init(int argc,", "std::string Text(", "")
(out / "lite_runtime.cpp").write_text(rt)

driver = Path("src/native_driver.cpp").read_text()
driver = driver.replace('#include "audio.h"', '#include "lite_rt.h"\n#include <stdexcept>')
driver = driver.replace('#include "show_pad.h"', '').replace('#include <immintrin.h>', '')
driver = splice(driver, "void NeonMain(", "  nd3d::Install", """PPCContext* guest;
uint32_t audio_slot, pads, running;
void NeonMain(PPCContext& ctx, uint8_t* base) {
  guest = &ctx;
  g_base = base;
""")
driver = driver.replace("native::Ask(native::kQuit);\n    return;", 'throw std::runtime_error("Neon initialisation failed");')
driver = splice(driver, "  const int32_t pad =", "}  // namespace\n\n// The 360", """  audio_slot = audio;
  pads = pad_state;
  running = state;
}

""")
driver = driver[:driver.index("  // Never back into")] + """}

#include "bridge.inc"
"""
(out / "native_driver.cpp").write_text(driver)
(out / "include").mkdir(exist_ok=True)
shutil.copyfile("src/nd3d.h", out / "include/nd3d.h")

# Preserve the upstream 26 shader variants. Convert only the syntax that differs.
ps = Path("../src/shaders/neon_ps.frag.hlsl").read_text()
ps = ps[ps.index("float4 Ge("):]
for a,b in [
    ("float4 main(In i) : SV_Target", "vec4 colour()"),
    ("i.tc0.xy", "tc0"), ("i.tc1.xy", "tc1"), ("i.col", "tint"),
    ("float4", "vec4"), ("float2", "vec2"), ("const ", ""), ("[unroll]", ""),
    ("dot(a, 1)", "dot(a, vec4(1))"), ("dot(q * q, 1)", "dot(q, q)"),
    ("vec4 sum = 0;", "vec4 sum = vec4(0);"), ("sqrt(s) : 0;", "sqrt(s) : 0.;")
]:
    ps = ps.replace(a, b)
assert all(f"case {i}:" in ps for i in range(26))
(out / "include/neon_ps.inc").write_text('R"GLSL(' + ps + ')GLSL"')
