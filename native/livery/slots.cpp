// Where the methods sit in Direct3D's own method tables, taken from the C view of the header
// rather than counted by hand.
#define CINTERFACE
#include <d3d12.h>
#include <cstddef>

#define AT(Table, Method) (offsetof(Table, Method) / sizeof(void*))
extern const size_t kBarrierSlot = AT(ID3D12GraphicsCommandList7Vtbl, Barrier);
extern const size_t kResetSlot = AT(ID3D12GraphicsCommandListVtbl, Reset);
extern const size_t kRegionSlot = AT(ID3D12GraphicsCommandListVtbl, CopyTextureRegion);
extern const size_t kResourceSlot = AT(ID3D12GraphicsCommandListVtbl, CopyResource);
extern const size_t kExecuteSlot = AT(ID3D12CommandQueueVtbl, ExecuteCommandLists);
