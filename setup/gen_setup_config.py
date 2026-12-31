"""Generate setup_config.h from patches/setup_data.json (and optional pinned_hashes.json)."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent
if (ROOT / "patches/setup_data.json").exists():
    PATCHES = ROOT / "patches"
    OUT = ROOT / "setup/setup_config.h"
else:
    PATCHES = ROOT.parent / "patches"
    OUT = ROOT / "setup_config.h"
data = json.loads((PATCHES / "setup_data.json").read_text(encoding="utf-8"))
pinned_path = PATCHES / "pinned_hashes.json"
pinned = json.loads(pinned_path.read_text(encoding="utf-8")) if pinned_path.exists() else {}

parents_order = ["emerus", "jugular", "tempesta", "thrax"]
lines = [
    "#pragma once",
    "#include <cstdint>",
    "",
    "// Generated from CarBox 3.3.1 release metadata. Contains no game content.",
    f"constexpr uint32_t kGameStamp = 0x{data['gameStamp']:08X}u;",
    f"constexpr uint32_t kGameImageSize = {data['gameImageSize']}u;",
    f"constexpr uint64_t kOriginalPacksSize = {data['packsSize']}ULL;",
    f"constexpr uint64_t kOriginalDataSize = {data['dataSize']}ULL;",
    f"constexpr uint64_t kTableOffset = {data['tableOffset']}ULL;",
    f"constexpr uint64_t kTableLength = {data['tableLength']}ULL;",
    f'constexpr char kOriginalTableHash[] = "{data["originalTableHash"]}";',
    f"constexpr uint64_t kHandlingOffset = {data['handlingOffset']}ULL;",
    f"constexpr uint64_t kHandlingLength = {data['handlingLength']}ULL;",
    f"constexpr int kHandlingChunks = {data['handlingChunks']};",
    f'constexpr char kOriginalHandlingHash[] = "{data["originalHandlingHash"]}";',
    f'constexpr char kTablePatchHash[] = "{data["tablePatchSha256"]}";',
    f'constexpr char kHandlingPatchHash[] = "{data["handlingPatchSha256"]}";',
    f'constexpr char kExpectedTable23Hash[] = "{pinned.get("table23Sha", "")}";',
    f'constexpr char kExpectedHandlingSpanHash[] = "{pinned.get("handlingSpanSha", "")}";',
    f"constexpr int kTableZopfliIter = {pinned.get('tableIter', 2)};",
    "",
    "struct ParentHandlingSpec {",
    "    const char* name;",
    "    uint64_t offset;",
    "    uint32_t packedSize;",
    "    uint32_t rawSize;",
    "    const char* rawSha;",
    "    uint64_t modelHash;",
    "    uint32_t joaat;",
    "};",
    "constexpr ParentHandlingSpec kParentSpecs[] = {",
]
for name in parents_order:
    p = data["parentSources"][name]
    lines.append(
        f'    {{"{name}", {p["offset"]}ULL, {p["packed"]}u, {p["size"]}u, "{p["sha256"]}", '
        f'0x{p["modelHash"]}ULL, 0x{p["joaat"]:08X}u}},'
    )
lines += [
    "};",
    "",
    "struct CarHandlingZmtSpec {",
    "    const char* model;",
    "    int parentIndex;",
    "    uint64_t modelHash;",
    "    uint32_t joaat;",
    "    uint32_t size;",
    "    const char* sha;",
    "};",
    "constexpr CarHandlingZmtSpec kCarHandlingSpecs[] = {",
]
for c in data["handlingZmts"]:
    pi = parents_order.index(c["parent"])
    lines.append(
        f'    {{"{c["model"]}", {pi}, 0x{c["modelHash"]}ULL, 0x{c["joaat"]:08X}u, {c["size"]}u, "{c["sha256"]}"}},'
    )
lines += [
    "};",
    "",
    "struct ChunkHint { int iter; int maxSplit; };",
    "constexpr ChunkHint kChunkHints[kHandlingChunks] = {",
]
hints = pinned.get("chunkHints", {})
for i in range(data["handlingChunks"]):
    h = hints.get(str(i))
    if h:
        lines.append(f"    {{{h[0]}, {h[1]}}},")
    else:
        lines.append("    {0, 0},")
lines.append("};")

OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text("\n".join(lines) + "\n", encoding="ascii")
print("Wrote", OUT)
