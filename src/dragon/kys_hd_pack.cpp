#include "kys_hd_pack.h"
#include "kys_environment.h"
#include "kys_assets.h"
#include "kys_map_geometry.h"
#include "kys_raster_job.h"
#include <unordered_set>
#include <glaze/glaze.hpp>
#include <algorithm>
#include <array>
#include <climits>
#include <cstring>
#include <format>
#include <fstream>
#include <ranges>
#include <stdexcept>

namespace kysppc
{
struct HdManifest
{
    int version{ };
    std::array<int, 2> logicalTile{ };
    std::map<std::string, int> banks;
};

struct HdBank
{
    int version{ };
    std::string bank;
    std::vector<HdRecord> sprites;
    std::vector<HdTileset> tilesets;
};

namespace
{
template <class T> bool readIndex(const std::string& file, T& output)
{
    std::ifstream data(file, std::ios::binary | std::ios::ate);
    if (!data) return false;
    const auto size = data.tellg();
    if (size <= 0 || size > 16 * 1024 * 1024) return false;
    std::string json(static_cast<size_t>(size), '\0');
    if (!data.seekg(0).read(json.data(), size)) return false;
    // Additional animation metadata can be ignored by a basic image reader.
    return !glz::read<glz::opts{ .error_on_unknown_keys = false }>(output, json);
}

std::string bankIndex(const std::string& bank, int version)
{
    if (version == 2)
    {
        if (bank == "scene") return "smap/index.json";
        if (bank == "world") return "mmap/index.json";
        if (bank.starts_with("fight/")) return std::format("fight/fight{:0>3}/anchors.json", bank.substr(6));
    }
    return bank + "/index.json";
}

bool imagePath(std::string_view path)
{
    if (path.size() > 256 || !(path.ends_with(".webp") || path.ends_with(".png"))) return false;
    constexpr std::string_view roots[] = { "mmap", "smap", "battle", "head", "item", "fight", "eft", "cloud", "art" };
    if (!std::ranges::contains(roots, path.substr(0, path.find('/')))) return false;
    const auto slash = path.rfind('/');
    if (slash == path.npos || path.find("//") != path.npos
        || path.substr(0, slash).find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-/") != path.npos)
        return false;
    const auto name = path.substr(slash + 1);
    const auto stem = name.substr(0, name.rfind('.'));
    if (stem.empty()) return false;
    if (path.starts_with("art/"))
        return path.find('/', 4) == slash
            && stem.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == stem.npos;
    const auto suffix = stem.find('-');
    return suffix != 0 && stem.substr(0, suffix).find_first_not_of("0123456789") == stem.npos
        && (suffix == stem.npos
            || (suffix + 1 < stem.size()
                && stem.substr(suffix + 1).find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == stem.npos));
}

const std::string* imageFor(const HdRecord& record, std::string_view portrait)
{
    if (portrait.empty()) return &record.image;
    if (!record.portraits) return nullptr;
    const auto it = record.portraits->find(portrait);
    return it != record.portraits->end() && imagePath(it->second) ? &it->second : nullptr;
}

bool validArt(const HdRecord& r)
{
    return r.x >= -8192 && r.x <= 8192 && r.y >= -8192 && r.y <= 8192
        && (r.scale == 1 || r.scale == 2 || r.scale == 4 || r.scale == 8)
        && ((r.width == 0 && r.height == 0)
            || (r.width > 0 && r.width <= 8192 && r.height > 0 && r.height <= 8192 && r.width % r.scale == 0
                && r.height % r.scale == 0))
        && imagePath(r.image) && (r.occlusion.empty() || imagePath(r.occlusion))
        && ((r.grid.empty() && r.period == 1)
            || (imagePath(r.grid)
                && (r.period == 2 || r.period == 4 || r.period == 8 || r.period == 16 || r.period == 32)));
}
}

const HdRecord* HdRecord::fighter(std::string_view key) const
{
    if (!fighters || key.empty()) return nullptr;
    const auto it = fighters->find(key);
    return it != fighters->end() && validArt(it->second) ? &it->second : nullptr;
}

bool CombatArtwork::parse(int& i, int argc, char** argv)
{
    const std::string_view option(argv[i]);
    if (option == "--vfx-extras" || option == "--no-vfx-extras")
    {
        if (extras != VfxExtras::Auto) throw std::runtime_error("Specify only one of --vfx-extras and --no-vfx-extras");
        extras = option == "--vfx-extras" ? VfxExtras::Required : VfxExtras::Disabled;
        return true;
    }
    if (option == "--no-fighters")
    {
        if (noFighters || !fighters.empty())
            throw std::runtime_error("--no-fighters cannot be combined with --fighters");
        noFighters = true;
        return true;
    }
    if (option == "--no-vfx")
    {
        if (noVfx || !vfx.empty()) throw std::runtime_error("--no-vfx cannot be combined with --vfx");
        noVfx = true;
        return true;
    }
    if (option != "--fighters" && option != "--vfx" && option != "--portraits") return false;
    if ((option == "--fighters" && noFighters) || (option == "--vfx" && noVfx))
        throw std::runtime_error(std::string(option) + " conflicts with its --no-* switch");
    auto& dir = option == "--fighters" ? fighters : option == "--portraits" ? portraits : vfx;
    if (!dir.empty() || i + 1 >= argc || !*argv[i + 1] || std::string_view(argv[i + 1]).starts_with("--"))
        throw std::runtime_error(std::string(option) + " requires one pack directory");
    dir = argv[++i];
    return true;
}

void CombatArtwork::validate(const std::optional<std::string>& base) const
{
    if (base && base->empty()
        && (!fighters.empty() || !vfx.empty() || !portraits.empty() || extras != VfxExtras::Auto || noFighters
            || noVfx))
        throw std::runtime_error("--classic cannot be combined with combat artwork");
    if (noVfx && extras == VfxExtras::Required)
        throw std::runtime_error("--vfx-extras cannot be combined with --no-vfx");
}

void HdPack::open(
    const std::string& mod, const std::optional<std::string>& path, const CombatArtwork& combat, int begin, int end)
{
    combat.validate(path);
    if (enabled() || (path && path->empty())) return;
    firstStance = begin;
    stanceEnd = end;
    auto isFightBank = [](const auto& entry)
    {
        return entry.first.starts_with("fight/") && entry.second > 0;
    };
    disableFighters = combat.noFighters;
    disableVfx = combat.noVfx;
    auto mount = [&](Slot slot, std::string dir, bool required)
    {
        if (!dir.ends_with('/') && !dir.ends_with('\\')) dir += '/';
        HdManifest manifest;
        if (!readIndex(dir + "pack.json", manifest) || (manifest.version != 1 && manifest.version != 2)
            || manifest.logicalTile != std::array{ iso::tileWidth, iso::tileHeight } || manifest.banks.empty())
        {
            if (required) throw std::runtime_error("Missing or unsupported HD pack: " + dir);
            return;
        }
        if (slot == Fighters && std::ranges::none_of(manifest.banks, isFightBank))
        {
            // A mod can use a standing pose pack before any attack is ready.
            // Reject a terrain-only WMP pack passed to the wrong switch.
            HdBank wmp;
            if (!manifest.banks.contains("battle") || !readIndex(dir + "battle/index.json", wmp) || wmp.version != 1
                || wmp.bank != "battle" || int(wmp.sprites.size()) != manifest.banks.at("battle")
                || std::ranges::none_of(wmp.sprites,
                    [&](const auto& r)
                    {
                        return r.id >= firstStance && r.id < stanceEnd && validArt(r);
                    }))
            {
                if (required) throw std::runtime_error("No fighter poses in " + dir);
                return;
            }
        }
        if (slot == Vfx && !manifest.banks.contains("eft"))
        {
            if (required) throw std::runtime_error("No EFT bank in " + dir);
            return;
        }
        if (slot == Portraits && (!manifest.banks.contains("head") || manifest.banks.at("head") <= 0))
        {
            if (required) throw std::runtime_error("No portrait bank in " + dir);
            return;
        }
        packs[slot].root = std::move(dir);
        packs[slot].version = manifest.version;
        packs[slot].counts = std::move(manifest.banks);
    };
    mount(Base, path.value_or(mod + "resource"), path.has_value());
    if (!hasBase() && !path) mount(Base, mod + "hd", false);
    if (!combat.fighters.empty())
        mount(Fighters, combat.fighters, true);
    else if (!combat.noFighters && !path)
        mount(Fighters, mod + "fighters", false);
    if (!combat.vfx.empty())
        mount(Vfx, combat.vfx, true);
    else if (!combat.noVfx && !path)
        mount(Vfx, mod + "vfx", false);
    if (!combat.portraits.empty())
        mount(Portraits, combat.portraits, true);
    else if (!path && !packs[Base].counts.contains("head"))
        mount(Portraits, mod + "portraits", false);
    if (combat.extras == CombatArtwork::VfxExtras::Required && !packs[Vfx].counts.contains("eft")
        && !packs[Base].counts.contains("eft"))
        throw std::runtime_error("--vfx-extras requires an EFT pack");
}

std::span<const HdRecord> HdPack::bank(Slot slot, const std::string& name)
{
    auto& pack = packs[slot];
    if (!pack.counts.contains(name)) return { };
    auto [it, fresh] = pack.indexes.try_emplace(name);
    if (fresh)
    {
        HdBank index;
        if (!readIndex(pack.root + bankIndex(name, pack.version), index) || index.version != 1 || index.bank != name
            || int(index.sprites.size()) != pack.counts.at(name))
            return { };
        std::ranges::sort(index.sprites, { }, &HdRecord::id);
        if (std::ranges::adjacent_find(index.sprites, { }, &HdRecord::id) != index.sprites.end()) return { };
        const auto folder = name == "scene" ? "smap" : name == "world" ? "mmap" : name == "battle" ? "battle" : "";
        for (auto& record : index.sprites)
        {
            record.packIndex = slot;
            // MMAP also contains item icons and WMP contains fighter poses.
            // Only direct, numbered tiles participate in map ID lookup.
            record.numberedTile = pack.version == 2 && *folder
                && !(name == "world" && record.image.starts_with("item/"))
                && !(name == "battle" && record.image.starts_with("battle/stances/"));
            if (record.numberedTile && !record.image.starts_with(std::format("{}/{}.", folder, record.id)))
                record.image.clear();    // A stale index must never redirect a tile to a different ID.
            if (record.fighters)
                for (auto& [key, pose] : *record.fighters)
                {
                    pose.packIndex = slot;
                    pose.id = record.id;
                    pose.source = record.source;
                }
        }
        it->second = std::move(index.sprites);
        if (slot == Base)
        {
            for (auto& sheet : index.tilesets) sheet.art.packIndex = Base;
            sheets[name] = std::move(index.tilesets);
        }
    }
    return it->second;
}

void HdPack::prefetchPortrait(int id)
{
    // The small index arrives with the pack manifests. Resolve one image
    // while the classic archive is in flight. Binding still checks the CRC
    // before allowing the picture to be drawn.
    if (id < 0 || !usesAssetBundles()) return;
    const Slot slot = packs[Portraits].counts.contains("head") ? Portraits : Base;
    const auto& pack = packs[slot];
    if (!pack.counts.contains("head") || !assetReady(pack.root + "head/index.json")) return;
    const auto heads = bank(slot, "head");
    const auto it = std::ranges::lower_bound(heads, id, { }, &HdRecord::id);
    if (it != heads.end() && it->id == id && validArt(*it)) requestAssetFiles(pack.root + it->image);
}

void HdPack::bind(
    const std::string& name, const std::vector<int>& ends, const std::vector<uint8_t>& bytes, SpriteGroup& group)
{
    if (ends.size() != group.size()) return;
    auto attach = [&](Slot slot)
    {
        for (const auto& record : bank(slot, name))
        {
            if (slot == Fighters && name == "battle" && (record.id < firstStance || record.id >= stanceEnd)) continue;
            if (disableFighters && name == "battle" && record.id >= firstStance && record.id < stanceEnd) continue;
            if (size_t(record.id) >= ends.size() || !validArt(record)) continue;
            if (record.numberedTile)
            {
                group[record.id].hd = &record;
                continue;
            }
            if (record.source > UINT32_MAX) continue;
            const auto start = record.id ? ends[record.id - 1] : 0;
            const auto finish = ends[record.id];
            if (start < 0 || finish <= start || size_t(finish) > bytes.size()) continue;
            const auto* data = bytes.data() + start;
            // The web packer checks the original CRC before discarding replaced
            // pixels. A zero-sized RLE header keeps decodeSprites surface-free.
            uint32_t source;
            if (finish - start == 12 && std::memcmp(data, "\0\0\0\0KHD1", 8) == 0)
                std::memcpy(&source, data + 8, sizeof(source));
            else
                source = SDL_crc32(0, data, finish - start);
            if (source == record.source) group[record.id].hd = &record;
        }
    };
    if (disableFighters && name.starts_with("fight/")) return;
    if (disableVfx && name == "eft") return;
    attach(Base);
    if (!disableFighters && (name == "battle" || name.starts_with("fight/"))) attach(Fighters);
    if (!disableVfx && name == "eft") attach(Vfx);
    if (name == "head") attach(Portraits);
}

template <class Range, class Select> void HdPack::prefetch(Range&& placements, Select select) const
{
    if (!usesAssetBundles()) return;
    // File scheduling only. Keep decode, drawing and fallback in their
    // original order, including on hosts where reads are synchronous.
    std::unordered_set<const HdRecord*> seen;
    std::string paths;
    for (const auto& tile : placements)
    {
        const auto* record = select(tile);
        if (!record || record->packIndex >= packs.size() || !seen.insert(record).second) continue;
        for (const auto* path : { &record->image, &record->grid, &record->occlusion })
        {
            if (path->empty() || (record->packIndex == Base && pages.contains(*path))) continue;
            paths += packs[record->packIndex].root + *path + '\n';
        }
    }
    if (!paths.empty()) requestAssetFiles(paths, true);
}

void HdPack::prefetchWorld(const SpriteGroup& sprites, std::span<const TBuildInfo> tiles) const
{
    if (!hasBase()) return;
    prefetch(tiles,
        [&](const auto& tile)
        {
            return size_t(tile.b) < sprites.size() ? sprites[tile.b].hd : nullptr;
        });
}

void HdPack::prefetchGroup(const SpriteGroup& sprites) const
{
    if (!enabled()) return;
    prefetch(sprites,
        [](const CachedSprite& sprite)
        {
            return sprite.hd;
        });
}

void HdPack::prefetchPoses(std::span<const HdRecord* const> poses) const
{
    prefetch(poses,
        [](const HdRecord* pose)
        {
            return pose;
        });
}

namespace
{
int divisorFor(int scale, int density)
{
    int divisor = 1;
    while (scale / (2 * divisor) >= density) divisor *= 2;
    return divisor;
}

std::shared_ptr<SDL_Surface> prepareImage(SDL_Surface* original, int divisor)
{
    SurfaceHandle input;
    input = original;
    if (!input || input->w > 8192 || input->h > 8192) return { };
    std::shared_ptr<SDL_Surface> result(SDL_ConvertSurface(input, SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
    // Filter every 2x2 footprint before applying a fractional scale.
    // Mip levels always end on whole tile boundaries.
    for (int n = 1; n < divisor && result; n *= 2) result = halfSizeArgb(result.get());
    return result;
}
}

ArtworkStatus HdPack::prepareUiImage(const HdRecord& record, std::string_view portrait, Uint64* iconDeadline) const
{
    if (!usesAssetBundles()) return ArtworkStatus::Ready;
    const auto* image = imageFor(record, portrait);
    if (!image) return ArtworkStatus::Failed;
    const auto& root = packs[record.packIndex].root;
    std::string paths;
    auto queue = [&](const std::string& file)
    {
        if (file.empty()) return;
        const auto it = pages.find(record.packIndex == Base ? file : std::to_string(record.packIndex) + "/" + file);
        if (it == pages.end() || it->second.divisor != divisorFor(record.scale, outputDensity))
            paths += root + file + '\n';
    };
    queue(*image);
    queue(record.occlusion);
    if (iconDeadline) queue(record.grid);
    if (paths.empty()) return ArtworkStatus::Ready;
    const auto status = requestAssetFiles(paths);
    // Queue the entire visible page even when the decode budget runs out.
    if (status == ArtworkStatus::Ready && iconDeadline)
    {
        const auto now = SDL_GetTicksNS();
        if (!*iconDeadline)
            *iconDeadline = now + 3'000'000;
        else if (now >= *iconDeadline)
            return ArtworkStatus::Loading;
    }
    return status;
}

struct HdPack::Lookahead::Impl
{
    struct Request
    {
        std::string file;
        int divisor;
    };

    std::vector<Request> queue;
    Request current;
    std::vector<char> bytes;
    std::shared_ptr<SDL_Surface> image;
    RasterJob job;    // Join before releasing the input and output.
};

HdPack::Lookahead::Lookahead() : impl(std::make_unique<Impl>()) { }

HdPack::Lookahead::~Lookahead() = default;

void HdPack::Lookahead::plan(const HdPack& pack, const SpriteGroup& sprites, std::span<const TBuildInfo> tiles)
{
    impl->queue.clear();
    if (pack.resident >= budget || !canReadAhead()) return;
    std::unordered_set<const HdRecord*> seen;
    for (const auto& tile : tiles)
    {
        if (size_t(tile.b) >= sprites.size()) continue;
        const auto* r = sprites[tile.b].hd;
        if (!r || r->packIndex != Base || !seen.insert(r).second) continue;
        for (const auto* file : { &r->image, &r->grid, &r->occlusion })
            if (!file->empty() && *file != impl->current.file && !pack.pages.contains(*file))
                impl->queue.push_back({ *file, divisorFor(r->scale, pack.outputDensity) });
    }
    if (!impl->queue.empty()) pack.prefetchWorld(sprites, tiles);
}

void HdPack::Lookahead::advance(HdPack& pack, bool background, bool spare)
{
    auto& p = *impl;
    const auto decode = [&p](bool)
    {
        p.image = prepareImage(loadSurfaceFromMem(p.bytes.data(), int(p.bytes.size())), p.current.divisor);
        return true;
    };
    if (!p.current.file.empty())
    {
        if (!p.job.advance(false, false, decode)) return;
        // A foreground open can win. Never replace or evict its result.
        if (p.image && !pack.pages.contains(p.current.file))
        {
            const size_t size = size_t(p.image->pitch) * p.image->h;
            if (pack.resident + size <= budget)
            {
                pack.pages.emplace(p.current.file, Page{ std::move(p.image), ++pack.tick, p.current.divisor });
                pack.resident += size;
            }
        }
        p.image.reset();
        p.current = { };
    }
    if (p.queue.empty() || pack.resident >= budget || (!spare && !RasterJob::threaded(background))) return;
    while (!p.queue.empty())
    {
        const auto& r = p.queue.back();
        if (!pack.pages.contains(r.file))
        {
            const auto file = pack.packs[Base].root + r.file;
            if (!assetReady(file)) return;
            std::ifstream data(file, std::ios::binary | std::ios::ate);
            const auto length = data.tellg();
            if (length > 0 && length <= 4 * 1024 * 1024)
            {
                p.bytes.resize(size_t(length));
                if (data.seekg(0).read(p.bytes.data(), length))
                {
                    p.current = std::move(p.queue.back());
                    p.queue.pop_back();
                    p.job.start(background, decode);
                    return;
                }
            }
        }
        p.queue.pop_back();
    }
}

std::shared_ptr<SDL_Surface> HdPack::load(unsigned slot, const std::string& relative, int divisor)
{
    if (slot >= packs.size()) return { };
    // A mod may use the same relative filename in independent packs.
    auto [it, fresh]
        = slot == Base ? pages.try_emplace(relative) : pages.try_emplace(std::to_string(slot) + "/" + relative);
    auto& page = it->second;
    page.access = ++tick;
    if (fresh || page.divisor != divisor)
    {
        if (page.image) resident -= size_t(page.image->pitch) * page.image->h;
        page.image.reset();
        page.divisor = divisor;
        page.image = prepareImage(loadSurfaceFromFile(packs[slot].root + relative), divisor);
        if (page.image) resident += size_t(page.image->pitch) * page.image->h;
    }
    return page.image;
}

HdSample HdPack::sample(const CachedSprite& sprite, int mapX, int mapY, bool variants)
{ return sprite.hd ? sample(*sprite.hd, mapX, mapY, variants) : HdSample{ }; }

std::span<const HdTileset> HdPack::tilesets(const std::string& bank) const
{
    auto it = sheets.find(bank);
    if (it == sheets.end()) return { };
    return it->second;
}

HdSample HdPack::sample(const HdRecord& r, int mapX, int mapY, bool variants, std::string_view portrait)
{
    const auto* path = imageFor(r, portrait);
    if (!path) return { };
    const int divisor = divisorFor(r.scale, outputDensity);
    const int scale = r.scale / divisor;
    auto image = load(r.packIndex, *path, divisor);
    if (!image || image->w % scale || image->h % scale
        || (r.width && (image->w * divisor != r.width || image->h * divisor != r.height)))
        return { };
    SDL_Rect rect{ 0, 0, image->w, image->h };
    if (variants && !r.grid.empty())
    {
        auto grid = load(r.packIndex, r.grid, divisor);
        if (grid && grid->w == rect.w * r.period && grid->h == rect.h * r.period)
        {
            rect.x = (mapX & (r.period - 1)) * rect.w;
            rect.y = (mapY & (r.period - 1)) * rect.h;
            image = std::move(grid);
        }
    }
    auto mask = r.occlusion.empty() ? nullptr : load(r.packIndex, r.occlusion, divisor);
    if (mask && (mask->w != rect.w || mask->h != rect.h)) mask.reset();
    return { std::move(image), std::move(mask), rect, r.x, r.y, scale };
}

void HdPack::trim()
{
    // Draw commands borrow shared pages until the presenter finishes the frame.
    if (resident <= budget) return;
    std::vector<decltype(pages)::iterator> order;
    for (auto it = pages.begin(); it != pages.end(); ++it)
        if (it->second.image.use_count() == 1) order.push_back(it);
    std::ranges::sort(order, { },
        [](auto it)
        {
            return it->second.access;
        });
    for (auto it : order)
    {
        const auto& image = it->second.image;
        resident -= size_t(image->pitch) * image->h;
        pages.erase(it);
        if (resident <= budget * 3 / 4) break;
    }
}

void TerrainCache::Plane::configure(int w, int h)
{
    image = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ARGB8888, nullptr, 0);
    if (!image) throw std::runtime_error(SDL_GetError());
    pixels.reset();
}

void TerrainCache::Plane::allocate()
{
    if (pixels) return;
    pixels = std::make_unique_for_overwrite<Uint32[]>(size_t(image->w) * image->h);
    image->pitch = image->w * int(sizeof(Uint32));
    image->pixels = pixels.get();
}

void TerrainCache::configure(int w, int h, int pixelsPerUnit)
{
    deferred.reset();
    // Classic retains the original full-map depth grid. HD samples only a
    // padded window, so even a 4x pack does not need a 4x full-map surface.
    density = pixelsPerUnit;
    width = w + (density == 1 ? 0 : 2 * marginX);
    height = h + (density == 1 ? 0 : 2 * marginY);
    base.configure(width * density, height * density);
    upper.configure(width * density, height * density);
    blocks.clear();
    viewport = { };
}

SDL_Rect TerrainCache::colorRegion(SDL_Rect view) const
{
    // HD uses a padded page already. The classic depth grid covers the
    // entire map, but only the visible neighborhood needs a color texture.
    if (density > 1) return { 0, 0, ground()->w, ground()->h };
    const int w = std::min(width, view.w + 2 * marginX);
    const int h = std::min(height, view.h + 2 * marginY);
    return { std::clamp(view.x - marginX, 0, width - w), std::clamp(view.y - marginY, 0, height - h), w, h };
}

void TerrainCache::begin(bool animated)
{
    events.clear();
    if (animated)
        placements.swap(previous);
    else
    {
        deferred.reset();
        ++layout;
        viewport = { };
    }
    placements.clear();
}

void TerrainCache::addEvent(int event, int x, int y, int depth)
{
    // Even an invisible frame keeps its place in the diagonal traversal.
    events.push_back({ placements.size(), event, y });
    placements.push_back({ nullptr, x, y, depth, false, true, DrawLayer::Event });
}

void TerrainCache::updateEvents(const SpriteGroup& sprites, const scene::EventTable& objects)
{
    bool changed = false;
    for (const auto& slot : events)
    {
        const int id = mapPicture::decode(objects[slot.event][scene::EventPicture]);
        auto& p = placements[slot.index];
        const auto* sprite
            = id > 0 && size_t(id) < sprites.size() ? &sprites[id == scene::ceilingMarker ? 0 : id] : nullptr;
        if (sprite == p.sprite) continue;
        p.sprite = sprite;
        p.y = slot.y - (id == scene::ceilingMarker ? scene::ceilingLift : 0);
        changed = true;
    }
    if (changed)
    {
        ++generation;
        viewport = { };
    }
}

void TerrainCache::selectTiles(std::span<const HdTileset> tilesets, const SpriteGroup& group, const scene::Grid* tiles,
    int originX, int originY, MapKind kind)
{
    if (tilesets.empty()) return;
    const bool hasElevation = kind == MapKind::Scene;

    struct Choice
    {
        const HdTileset* sheet;
        int col, row;
    };

    // Collect choices before mutating any placements. Later matches are more
    // specific, e.g. a complete connected pond can replace a generic shore.
    std::map<std::array<int, 3>, Choice> choices;
    // Each rule starts with a required ID. Index its possible origins once
    // so a shoreline with 46 corner cases doesn't scan the map 46 times.
    std::unordered_map<int, std::vector<std::pair<int, int>>> origins;
    auto originKey = [](int id, int layer)
    {
        return id * battle::terrainPlanes + layer;
    };
    for (int layer : { scene::Ground, scene::Building })
        for (int i = 0; i < scene::side; ++i)
            for (int j = 0; j < scene::side; ++j)
            {
                const int word = tiles[layer][i][j];
                if (word >= 0 && (!hasElevation || !tiles[scene::Elevation][i][j]))
                    origins[originKey(mapPicture::decode(word), layer)].emplace_back(i, j);
            }
    for (const auto& set : tilesets)
    {
        const auto& art = set.art;
        if (!validArt(art) || !art.width || !art.occlusion.empty() || !art.grid.empty() || set.layer < scene::Ground
            || set.layer > scene::Building || set.cols < 1 || set.cols > 128 || set.rows < 1 || set.rows > 128
            || art.width % (set.cols * art.scale) || art.height % (set.rows * art.scale)
            || size_t(set.id) >= group.size() || !group[set.id].hd)
            continue;
        for (const auto& rule : set.rules)
        {
            if (rule.match.empty() || rule.dx < -scene::last || rule.dx > scene::last || rule.dy < -scene::last
                || rule.dy > scene::last || rule.w < 1 || rule.h < 1 || rule.w > 128 || rule.h > 128 || rule.row < 0
                || rule.row > 127 || rule.col < 0 || rule.col > 127 || (!rule.phaseY && rule.row > set.rows - rule.h)
                || (!rule.phaseX && rule.col > set.cols - rule.w))
                continue;
            int x0 = 0, y0 = 0, x1 = scene::last, y1 = scene::last;
            for (const auto& r : rule.match)
            {
                if (r.layer < scene::Ground || r.layer > scene::Building || r.dx < -scene::last || r.dx > scene::last
                    || r.dy < -scene::last || r.dy > scene::last || r.w < 1 || r.w > scene::side || r.h < 1
                    || r.h > scene::side || size_t(r.id) >= group.size() || !group[r.id].hd)
                {
                    x1 = -1;
                    break;
                }
                x0 = std::max(x0, -r.dx);
                x1 = std::min(x1, scene::side - r.dx - r.w);
                y0 = std::max(y0, -r.dy);
                y1 = std::min(y1, scene::side - r.dy - r.h);
            }
            if (x1 < x0 || y1 < y0) continue;
            const auto& first = rule.match.front();
            const auto candidates = origins.find(originKey(first.id, first.layer));
            if (candidates == origins.end()) continue;
            for (auto [cx, cy] : candidates->second)
            {
                const int i = cx - first.dx, j = cy - first.dy;
                if (i < x0 || j < y0 || i > x1 || j > y1) continue;
                if (!std::ranges::all_of(rule.match,
                        [&](const HdRegion& r)
                        {
                            for (int x = i + r.dx; x < i + r.dx + r.w; ++x)
                                for (int y = j + r.dy; y < j + r.dy + r.h; ++y)
                                {
                                    const auto word = tiles[r.layer][x][y];
                                    if (word < 0 || mapPicture::decode(word) != r.id
                                        || (hasElevation && tiles[scene::Elevation][x][y]))
                                        return false;
                                }
                            return true;
                        }))
                    continue;
                for (int u = 0; u < rule.w; ++u)
                    for (int v = 0; v < rule.h; ++v)
                    {
                        const int x = i + rule.dx + u, y = j + rule.dy + v;
                        const int a = std::clamp(x, 0, scene::last), b = std::clamp(y, 0, scene::last);
                        if (set.layer == scene::Building && (x != a || y != b)) continue;
                        const auto word = tiles[set.layer][a][b];
                        if (word < 0 || mapPicture::decode(word) != set.id
                            || (hasElevation && tiles[scene::Elevation][a][b]))
                            continue;
                        const int col = rule.col + (rule.phaseX ? x : u);
                        const int row = rule.row + (rule.phaseY ? y : v);
                        choices[{ x, y, set.layer }]
                            = { &set, (col % set.cols + set.cols) % set.cols, (row % set.rows + set.rows) % set.rows };
                    }
            }
        }
    }
    if (choices.empty()) return;
    for (auto& p : placements)
    {
        if ((p.layer != DrawLayer::Ground && p.layer != DrawLayer::Building) || p.shiftedCell >= 0 || !p.sprite->hd)
            continue;
        const auto [x, y] = iso::cell(p.x - originX, p.y - originY);
        const auto plane = p.layer == DrawLayer::Ground ? scene::Ground : scene::Building;
        auto it = choices.find({ x, y, plane });
        if (it == choices.end() || it->second.sheet->id != p.sprite->hd->id) continue;
        const auto& c = it->second;
        p.sheet = c.sheet;
        p.col = c.col;
        p.row = c.row;
    }
}

void TerrainCache::finish()
{
    if (placements != previous)
    {
        ++generation;
        viewport = { };
    }
    previous.clear();
}

void TerrainCache::resolve(
    MapPlan& plan, HdPack& hd, SDL_Rect area, int originX, int originY, const DosPalette& palette, bool withEnvironment)
{
    plan.draws.clear();
    plan.usesPalette = plan.usesLegacy = false;
    plan.palette = palette;
    const auto onPage = [&](const Placement& p)
    {
        if (!p.sprite) return false;    // Hidden event frame.
        const auto* record = p.sprite->hd;
        const auto* base = p.sprite->surface.get();
        const auto visible = [&](int x, int y, int w, int h)
        {
            const int left = p.x - originX - area.x - x, top = p.y - originY - area.y - y;
            return left < area.w && top < area.h && left + w > 0 && top + h > 0;
        };
        // Include both bounding boxes. A missing replacement still has
        // to show the correctly positioned legacy image at the viewport edge.
        const int adjust = base && base->format == SDL_PIXELFORMAT_INDEX8 ? 1 : 0;
        const bool caster = withEnvironment && record && record->height
            && visible(record->x + record->height / record->scale, record->y,
                (record->width + 2 * record->height) / record->scale, 3 * record->height / record->scale);
        return caster || (base && visible(p.sprite->anchorX - adjust, p.sprite->anchorY - adjust, base->w, base->h))
            || (record
                && (!record->width
                    || visible(record->x, record->y, record->width / record->scale, record->height / record->scale)))
            || (p.sheet
                && visible(p.sheet->art.x, p.sheet->art.y, p.sheet->art.width / p.sheet->cols / p.sheet->art.scale,
                    p.sheet->art.height / p.sheet->rows / p.sheet->art.scale));
    };
    auto visible = placements | std::views::filter(onPage);
    hd.prefetch(visible,
        [](const Placement& p)
        {
            return p.sheet ? &p.sheet->art : p.sprite->hd;
        });
    for (const auto& p : visible)
    {
        MapPlan::Tile draw;
        draw.x = p.x - originX;
        draw.y = p.y - originY;
        const auto* record = p.sprite->hd;
        const auto* base = p.sprite->surface.get();
        const int adjust = base && base->format == SDL_PIXELFORMAT_INDEX8 ? 1 : 0;
        draw.shiftedCell = p.shiftedCell;
        const auto [x, y] = draw.cell();
        if (p.sheet)
        {
            draw.hd = hd.sample(p.sheet->art);
            auto& src = draw.hd.source;
            src.w /= p.sheet->cols;
            src.h /= p.sheet->rows;
            src.x = p.col * src.w;
            src.y = p.row * src.h;
        }
        if (!draw.hd.image && record) draw.hd = hd.sample(*record, x, y, true);
        if (!draw.hd.image)
        {
            if (!base || (adjust && base->w <= 1 && base->h <= 1)) continue;
            plan.usesPalette |= adjust != 0;
            plan.usesLegacy = true;
        }
        draw.sprite = p.sprite;
        draw.depth = p.depth;
        draw.building = p.building;
        draw.blocks = p.blocks;
        draw.layer = p.layer;
        draw.order = int(&p - placements.data());
        plan.draws.push_back(std::move(draw));
    }
    usesPalette = plan.usesPalette;
}

bool MapPlan::Tile::touchesWorldPatch(SDL_Rect area) const
{
    const int left = x - hd.x, top = y - hd.y;
    const int w = hd.source.w / hd.scale, height = hd.source.h / hd.scale;
    const int halo = depth == INT_MIN ? 8 : std::max(height, 80);
    return left - halo <= area.x + area.w && left + w + halo >= area.x && top - halo <= area.y + area.h
        && top + height + 2 * halo >= area.y;
}

void MapPlan::queue(TileBatch& batch, const Target& target, Environment* environment, const HdDraw* actor) const
{
    const auto& [ground, area, density, clips, blocks, buildings, emptyBlock, depthOnly] = target;
    for (const auto& clip : clips)
    {
        if (!clip.w || !clip.h) continue;
        if (!depthOnly) SDL_FillSurfaceRect(ground, &clip, blocks && !(buildings && density == 1) ? 0xff000000 : 0);
        if (blocks)
            for (int y = clip.y; y < clip.y + clip.h; ++y)
                std::fill_n(blocks + y * ground->w + clip.x, clip.w, buildings ? -1 : emptyBlock);
    }
    // The original battle building plane starts at alpha 1.
    if (buildings && !depthOnly) SDL_FillSurfaceRect(buildings, nullptr, density == 1 ? 0x01000000 : 0);
    SpriteDraw draw;
    draw.terrain = true;
    draw.depthOnly = depthOnly;
    draw.blockScale = density;
    draw.blockWidth = ground->w;
    draw.blockHeight = ground->h;
    draw.clip = { 0, 0, area.w, area.h };
    draw.palette = palette;
    const float scale = float(density);
    const auto paint = [&](SDL_Surface* surface)
    {
        if (draw.hd.image)
        {
            for (const auto& clip : clips)
                if (clip.w && clip.h) batch.add(draw, surface, clip, scale, scale);
        }
        else
        {
            batch.flush(scale, scale);
            executeSprite(draw, surface, scale, scale);
        }
    };
    const auto stamp = [&](const Tile& tile)
    {
        if (depthOnly && !tile.blocks) return;
        draw.x = tile.x - area.x;
        draw.y = tile.y - area.y;
        draw.hd = tile.hd;
        draw.sprite = tile.sprite;
        draw.blocks = tile.blocks ? blocks : nullptr;
        draw.depth = tile.depth;
        if (environment)
        {
            const auto [x, y] = tile.cell();
            if (auto replacement = environment->place(draw, x, y, tile.layer, tile.order); replacement.image)
            {
                // The replacement owns color only. Preserve the original
                // tile's coverage and depth, even below a lotus variant.
                if (draw.blocks)
                {
                    draw.depthOnly = true;
                    paint(ground);
                    draw.depthOnly = false;
                    draw.blocks = nullptr;
                }
                draw.hd = std::move(replacement);
            }
        }
        paint(tile.building && buildings ? buildings : ground);
    };
    // The world interleaves its traveller by depth. Scenes have a per-pixel
    // depth mask and composite the traveller against the finished terrain.
    // Flattened battles (buildings==nullptr && emptyBlock<0) must preserve the
    // two-plane order (all ground tiles first, then all building tiles) even
    // when EXPAND_GROUND=0 interleaves them in diagonal traversal order.
    if (!actor && !buildings && emptyBlock < 0)
    {
        for (const auto& tile : draws)
            if (!tile.building) stamp(tile);
        for (const auto& tile : draws)
            if (tile.building) stamp(tile);
        return;
    }
    bool inserted = false;
    const auto insert = [&]
    {
        stamp({ actor->sprite, actor->hd, actor->x, actor->y, actor->depth });
        inserted = true;
    };
    for (const auto& tile : draws)
    {
        if (actor)
        {
            if (!inserted && tile.depth > actor->depth) insert();
            if (!tile.touchesWorldPatch(area)) continue;
        }
        stamp(tile);
    }
    if (actor && !inserted) insert();
}

void TerrainCache::rasterize(const Page& page, Environment* environment, bool depthOnly)
{
    if (!depthOnly)
    {
        base.allocate();
        if (battle) upper.allocate();
    }
    const SDL_Rect full{ 0, 0, ground()->w, ground()->h };
    blocks.resize(size_t(full.w) * full.h);
    page.tiles.queue(
        batch, { ground(), page.area, density, { &full, 1 }, blocks.data(), buildings(), 0, depthOnly }, environment);
    batch.flush(float(density), float(density));
}

void TerrainCache::ensureColor()
{
    if (!deferred) return;
    rasterize(*deferred, nullptr, false);
    deferred.reset();
}

SDL_Rect TerrainCache::render(HdPack& hd, MapKind kind, const DosPalette& palette, SDL_Rect view, SDL_Point origin,
    Environment* environment, bool gpu)
{
    // A cached color layer may include the optional aquatic variants even
    // when the original placements and the camera have not changed.
    if (battle != (kind == MapKind::Battle) || decorated != bool(environment)
        || (environment && !environment->hasScene()))
        viewport = { };
    if (!viewport.w || view.x < viewport.x || view.y < viewport.y || view.x + view.w > viewport.x + width
        || view.y + view.h > viewport.y + height)
    {
        viewport = density == 1 ?
            SDL_Rect{ 0, 0, width, height } :
            SDL_Rect{ view.x - (width - view.w) / 2, view.y - (height - view.h) / 2, width, height };
        decorated = environment != nullptr;
        battle = kind == MapKind::Battle;
        const SDL_Rect area{ viewport.x - origin.x, viewport.y - origin.y, width, height };
        deferred.reset();
        Page page{ { }, area };
        resolve(page.tiles, hd, area, origin.x, origin.y, palette, decorated);
        if (environment) environment->beginScene(width, height, area.x, area.y);
        const bool depthOnly = gpu && !environment;
        rasterize(page, environment, depthOnly);
        if (depthOnly) deferred = std::move(page);
        ++surfaceRev;
    }
    if (!gpu) ensureColor();
    if (environment) environment->beginView(view.x - viewport.x, view.y - viewport.y);
    return { (view.x - viewport.x) * density, (view.y - viewport.y) * density, view.w * density, view.h * density };
}
}    // namespace kysppc
