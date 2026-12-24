#pragma once

#include <cstddef>

// The game packs the images of the movies in texture pages (16 MiB each on
// Ultra). It keeps every page in its 4 GiB until all movies are loaded, and then
// Direct3D keeps a copy of each in the same 4 GiB. Here the pixels live outside
// the address space (a few pages are mapped at a time) and the textures in video
// memory; after a device reset they are filled again from those pixels.
namespace HookCrashers::Core::TexturePages {

// Needs the hooks of GamePoolExpansion, which hand out the page memory.
bool Install();
void Shutdown();

// The game is allocating `size` bytes: the view for the page being created on
// this thread, or null when the request is for something else.
void* TakePageMemory(int size);

} // namespace HookCrashers::Core::TexturePages
