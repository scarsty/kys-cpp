#pragma once
#include <memory>
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

namespace kysppc
{
// Assigning a raw pointer transfers ownership; conversions and get() only borrow it.
template <class T, auto Destroy> class ResourceHandle
{
    struct Deleter
    {
        void operator()(T* p) const
        {
            if (p) Destroy(p);
        }
    };

    std::unique_ptr<T, Deleter> value_;

public:
    ResourceHandle() = default;
    ResourceHandle(ResourceHandle&&) = default;
    ResourceHandle& operator=(ResourceHandle&&) = default;

    ResourceHandle& operator=(T* p)
    {
        if (p != value_.get()) value_.reset(p);
        return *this;
    }

    T* get() const { return value_.get(); }

    operator T*() const { return get(); }

    T* operator->() const { return get(); }

    void reset() { value_.reset(); }
};

using PaletteHandle = ResourceHandle<SDL_Palette, SDL_DestroyPalette>;
using SurfaceHandle = ResourceHandle<SDL_Surface, SDL_DestroySurface>;
using FontHandle = ResourceHandle<TTF_Font, TTF_CloseFont>;
using TextureHandle = ResourceHandle<SDL_Texture, SDL_DestroyTexture>;
using WindowHandle = ResourceHandle<SDL_Window, SDL_DestroyWindow>;
using RendererHandle = ResourceHandle<SDL_Renderer, SDL_DestroyRenderer>;

}    // namespace kysppc
