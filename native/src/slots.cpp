// Where the three methods sit in Direct3D's own method tables, taken from the C view of the
// header rather than counted by hand.
#define CINTERFACE
#include <d3d12.h>
#include <cstddef>

extern const size_t kBarrierSlot = offsetof(ID3D12GraphicsCommandList7Vtbl, Barrier) / sizeof(void*);
extern const size_t kResetSlot = offsetof(ID3D12GraphicsCommandListVtbl, Reset) / sizeof(void*);
extern const size_t kExecuteSlot = offsetof(ID3D12CommandQueueVtbl, ExecuteCommandLists) / sizeof(void*);
