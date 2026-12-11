// A map's graphics before its first frame (MapPrefetch.h).
#include <vcl.h>
#pragma hdrstop

#include "MapPrefetch.h"

#if defined(VERITY_GAME_0329K)
#include "Fileprotection.h"
#endif
#include "Gfxprotection.h"
#include "Itemvalue.h"
#include "Itemvalues.h"
#include "Mapprotection.h"
#include "Mapwarp.h"
#include "Stringunit.h"
#include "Sys_items.h"
#include "Sys_npcs.h"
#include "Tmainform.h"

#include <compat/Paths.h>
#include <verity/asset/Assets.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace {

using Layer = unsigned short[250][250];

// The bitmap of a map layer's graphic id: the id + 100 in its library (Gfx_maptiles.cpp and the other map units).
void AddLayer(std::set<std::uint16_t>& ids, const Layer& layer)
{
    for (int x = 0; x < 250; ++x) {
        for (int y = 0; y < 250; ++y) {
            if (layer[x][y] > 0)
                ids.insert(static_cast<std::uint16_t>(layer[x][y] + 100));
        }
    }
}

// Starts getting the bitmaps; VerityPrefetchMapGraphics waits for all libraries at once.
void Prefetch(int library, const std::set<std::uint16_t>& ids)
{
    if (ids.empty())
        return;
#if defined(VERITY_GAME_0329K)
    const std::string path = compat::ResolvePath(MainForm->files->GetGfxPath(library).c_str()); // FileController
#else
    const std::string path = compat::ResolvePath(MainForm->strings->GetGfxPath(library).c_str());
#endif
    verity::asset::PrefetchBitmaps(path, std::vector<std::uint16_t>(ids.begin(), ids.end()));
}

// An npc of the game's list: 0.0.28 keeps them by value, 0.3.29K by pointer.
#if defined(VERITY_GAME_0329K)
const Npc& NpcOf(const Npc* npc)
{
    return *npc;
}
#else
const Npc& NpcOf(const Npc& npc)
{
    return npc;
}
#endif

#if !defined(RESOURCES_PER_GRAPHIC)
// 0.3.29K writes the same 40 inline (Gfx_mapnpcs.cpp: 40 * graphic_id + 61).
#define RESOURCES_PER_GRAPHIC 40
#endif

} // namespace

void VerityPrefetchMapGraphics()
{
    const MapController& map = *MainForm->map;
    std::set<std::uint16_t> tiles;
    AddLayer(tiles, map.ground_tiles);
    AddLayer(tiles, map.overlay_tiles);
    std::set<std::uint16_t> walls;
    AddLayer(walls, map.walls);
    AddLayer(walls, map.walls_next_row);
    std::set<std::uint16_t> objects;
    AddLayer(objects, map.objects);
    std::set<std::uint16_t> masks;
    AddLayer(masks, map.masks);
    AddLayer(masks, map.top_masks);
    std::set<std::uint16_t> tops;
    AddLayer(tops, map.top_tiles);
    std::set<std::uint16_t> shadows;
    AddLayer(shadows, map.blend_tiles);

    // An npc's bitmaps: RESOURCES_PER_GRAPHIC from RESOURCES_PER_GRAPHIC * graphic + 61 (Sys_npcs.cpp).
    std::set<std::uint16_t> npcs;
    for (const auto& listed : MainForm->npcs->npcs) {
        const Npc& npc = NpcOf(listed);
        if (npc.graphic <= 0)
            continue;
        const int base = RESOURCES_PER_GRAPHIC * npc.graphic + 61;
        for (int i = 0; i < RESOURCES_PER_GRAPHIC; ++i)
            npcs.insert(static_cast<std::uint16_t>(base + i));
    }
    // An item on the ground: bitmap 2 * graphic + 101 of graphic = the item's graphic - 1, gold by its pile
    // (134 to 138, Gfx_game.cpp); 2 * graphic + 102 is its inventory picture.
    std::set<std::uint16_t> items;
    const auto add_item = [&items](int graphic) {
        items.insert(static_cast<std::uint16_t>(2 * graphic + 101));
        items.insert(static_cast<std::uint16_t>(2 * graphic + 102));
    };
    for (const MapItem& item : MainForm->map_items->items) {
        if (item.item_id == ItemId_Gold) {
            for (int graphic = 134; graphic <= 138; ++graphic)
                add_item(graphic);
            continue;
        }
        const int graphic = MainForm->item_values->GetGraphic(item.item_id) - 1;
        if (graphic >= 0)
            add_item(graphic);
    }

    Prefetch(GfxLibrary_MapTiles, tiles);
    Prefetch(GfxLibrary_MapWalls, walls);
    Prefetch(GfxLibrary_MapObjects, objects);
    Prefetch(GfxLibrary_MapMasks, masks);
    Prefetch(GfxLibrary_MapTops, tops);
    Prefetch(GfxLibrary_Shadows, shadows);
    Prefetch(GfxLibrary_Npcs, npcs);
    Prefetch(GfxLibrary_MapItems, items);
    verity::asset::WaitForBitmaps();

    // Then, at low priority, those of the maps this one warps to.
    std::set<int> neighbours;
    for (const MapWarp& warp : map.warps) {
        if (warp.dest_map > 0 && warp.dest_map != map.loaded_map_id)
            neighbours.insert(warp.dest_map);
    }
    verity::asset::PrefetchMaps(std::vector<int>(neighbours.begin(), neighbours.end()));
}
