#pragma once
#include <cstdint>

// Generated from CarBox 3.3.1 release metadata. Contains no game content.
constexpr uint32_t kGameStamp = 0x6AF783D4u;
constexpr uint32_t kGameImageSize = 184995840u;
constexpr uint64_t kOriginalPacksSize = 4798213264ULL;
constexpr uint64_t kOriginalDataSize = 481544304ULL;
constexpr uint64_t kTableOffset = 177422352ULL;
constexpr uint64_t kTableLength = 9105758ULL;
constexpr char kOriginalTableHash[] = "76db5d377e2347ddace23387c999fedfaf57deec7d555f1aec9cb654a54a76c0";
constexpr uint64_t kHandlingOffset = 473280512ULL;
constexpr uint64_t kHandlingLength = 238272ULL;
constexpr int kHandlingChunks = 59;
constexpr char kOriginalHandlingHash[] = "94c04aa857f8d0b72e4570e9686687271333d25c28748b330f9bc1b3b4d7bb0a";
constexpr char kTablePatchHash[] = "da3649687bdf21dd927bc8bf7dd054229a4d855a381c97a5be6099ce97c7e94d";
constexpr char kHandlingPatchHash[] = "fa1b7a25781a6f0545bb0f25d1ca4ba8b6b9b2d0e59f968207b348e3d59e6823";
constexpr char kExpectedTable23Hash[] = "d97d14b83d3aa75b117f86d93c0ea6c3ef0c365b7ce815d3d9ddf74650393358";
constexpr char kExpectedHandlingSpanHash[] = "7f4c24ec96d4104b81e8739b6dbf5ba0367260cecb5652111c50a3b0898b01ba";
constexpr int kTableZopfliIter = 2;

struct ParentHandlingSpec {
    const char* name;
    uint64_t offset;
    uint32_t packedSize;
    uint32_t rawSize;
    const char* rawSha;
    uint64_t modelHash;
    uint32_t joaat;
};
constexpr ParentHandlingSpec kParentSpecs[] = {
    {"emerus", 172183568ULL, 3544u, 32736u, "96ab180f85cbf5a96d021c35b7d877a0a9f36a04840206acac6e545eafdb4d4b", 0x9132b1fa6b156c7cULL, 0x4EE74355u},
    {"jugular", 176779280ULL, 2410u, 17840u, "4c19262a7c5a68564254efd1ca0adc58f1bf75fa38f1492f72d6746ce269edc6", 0x910b1f8191b0be04ULL, 0xF38C4245u},
    {"tempesta", 197242896ULL, 2414u, 17840u, "0350768a3614fd1ddeefcbef68c9c232e9277999a1c9fda02fd921151f0bb29a", 0xc5dfeb180225a12aULL, 0x1044926Fu},
    {"thrax", 197398544ULL, 2417u, 17840u, "5a3c33e2a9e7ec0b9d5437be8fa2295e985cbfc81c25e08398d8145ba5514eee", 0x98616824b640027aULL, 0x3E3D1F59u},
};

struct CarHandlingZmtSpec {
    const char* model;
    int parentIndex;
    uint64_t modelHash;
    uint32_t joaat;
    uint32_t size;
    const char* sha;
};
constexpr CarHandlingZmtSpec kCarHandlingSpecs[] = {
    {"cadvsr23", 0, 0x13d96d832328e7baULL, 0x7D0454ABu, 32752u, "509053ae12036489d9c4d4e8a476236d7a290e89174c00de1c3bc78bda5766d7"},
    {"vulcanamr", 0, 0x16dd0800bf6f6b5bULL, 0x91495763u, 32752u, "ec7986709f3a5a8a75fedd27dcfd34040bdaf161700d6ba5dced9cebb3a0473c"},
    {"aventador", 2, 0x242b261126313b2eULL, 0x70A9FE89u, 17856u, "b41719672fc65de0ab7213a46732f888bfdbe76e9ed74b2ce94c8e813b8eb0b6"},
    {"rs6gt", 1, 0x60c1e082ecb60424ULL, 0x39B45A87u, 17856u, "ec26a299fa170546e2b6d890e35dc3d07cdd20d092900467bc563b14494459fd"},
    {"voiturenoire", 3, 0x0107ab99f2f16771ULL, 0x9C346C39u, 17856u, "edb227ccbcc2a8b4266eb679fdf76c773799005d335a1ed215392c9cd04ddc1a"},
    {"chiron", 3, 0x283428912a66181eULL, 0x64B43298u, 17856u, "b57241a3c16194f510a3333897def91275b4e4d28b346d80579640b8b77ed0fc"},
    {"divo", 3, 0xd2cd40e42b352ce0ULL, 0x59981E36u, 17856u, "2ab501c868883c76e9e83c9e91b52ac0fb965541bbc12b7312df5684f4aa28bb"},
    {"bmwm3", 1, 0x5b6ff94d9d56ca49ULL, 0x4F5810FEu, 17856u, "6094aa7b70794bd88af0d0078aab794a861c513ac1b723acdca3b46779be3242"},
    {"sf90xx", 2, 0x48a54dc19329f8b6ULL, 0x501158BAu, 17856u, "430fe19e06071a834632ddcc36c42592290a0a17ee7f79dc0f273b99daa528f9"},
    {"jesko", 0, 0x394197903ea7d00aULL, 0xDBFB4E97u, 32752u, "837dc7b769f558d67565c5a008d1c99b3b9cdbd9d4b1f46ab321f9dea31fdb87"},
    {"mclarenw1", 0, 0x3aef7c326e118f40ULL, 0x9ED48F11u, 32752u, "40ad36a4ffd5bd392d7d1ea13600625c81ae351ea285abc26e61e2ee451210f9"},
    {"f12cilindri", 0, 0xd0d337bda8ccb6ebULL, 0xA57F2DE4u, 32752u, "30329ac744cf85058a90006ae53833632e875094428561a6855d23989c245b30"},
    {"etrongt", 1, 0x1d547381faf89fe6ULL, 0x52B6A1A6u, 17856u, "4cd2acd2c84c8661942344500142fc35129926c4e2b342c7604e81cad839a934"},
    {"f849", 2, 0xaf70ab8b1d996944ULL, 0x8DE614D1u, 17856u, "c2080147b2a5f3d496c15b7eea6cf8b1f70a10b7b1c7c12f3366760e0afefc49"},
    {"centenarior", 2, 0x487ce3765e6c80c8ULL, 0x78CE0778u, 17856u, "4b3f98a78e8a7abdb0e42c1eb174bd20ef6153ecff58a6ab409d7d651fe58e7f"},
    {"centenario", 2, 0x06aba0d36d0cf683ULL, 0x0EC5521Eu, 17856u, "9a6917924e53136ae10a35a59b6a82058e318d105f7d00451722acf881c0b65b"},
    {"gt3rs", 0, 0x3464168f0c273936ULL, 0x1F48A6EEu, 32752u, "6b966be62c1c7c6e0cc72dd5299bd9335a48a824f603abaf3188f2da6c1ce80f"},
    {"huracanevo", 2, 0xfd14793ec3b35a2cULL, 0x870C3C2Fu, 17856u, "49a5ccb1bcec5c5fca636517794a0128de1cbd16ef9f536581713aec6ac83066"},
    {"bmwm4", 1, 0x7996c4615c5d466bULL, 0x88DC0405u, 17856u, "e34db627a478c26b168ac44812c2ce0e89a7a79a4f6adaf783c5fcb7a4f0868a"},
    {"amgone", 2, 0x0e8d5c7b429b5e8cULL, 0x694C6717u, 17856u, "d158f4469584eeb8dfb556245172fbdb115ddcc9f824215c5d80fae1f2e105dd"},
    {"terzo", 2, 0x474e8116ca115be9ULL, 0x80E53154u, 17856u, "b539e7551c8dc3bc78153fbf7be58d404d54685c9d5a5ca7c8d7ac87ce46df8f"},
    {"senna", 0, 0x6397321ed6b433f0ULL, 0xE6224504u, 32752u, "957b3b0c666ed1b58bb54c3f9c0abb063b84a7dbfd1fa1c389d0644f7e74b0ab"},
    {"tourbillon", 3, 0x4de45a1d4687cd14ULL, 0x6829F505u, 17856u, "be475444a45d04a9baef17ecbda1ae415b9951c14de7598dc7bd0f159572d19a"},
};

struct ChunkHint { int iter; int maxSplit; };
constexpr ChunkHint kChunkHints[kHandlingChunks] = {
    {5, 15},
    {0, 0},
    {0, 0},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {40, 15},
    {5, 15},
    {90, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {5, 15},
    {40, 15},
    {15, 15},
    {5, 15},
    {5, 15},
    {0, 0},
    {5, 15},
};
