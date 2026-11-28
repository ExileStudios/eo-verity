// ADAPTATIONS.md A-TILEBITS: MapContainer::GetTileSpecValueAt reads the map's tile bits at 2x + 2 * width * y before
// any bounds check. The sit request (Packets.cpp Chair_Execute) passes the client's x and y as sent (0..252), and the
// locker requests pass a tile next to the player, which can lie past the map's edge; both index past the map's bits.
// BCB5's vector<bool> read the heap beyond them, and whatever the bit was, no special tile lies outside the map, so
// the answer was -1 ("not special"). Standard C++ leaves the read undefined; MSVC's checked vector<bool> aborts the
// server ("vector<bool> subscript out of range"). The tests must answer -1 for tiles past the bits, without aborting
// under debug iterators or AddressSanitizer, and must still find a special tile inside the map.
#include <gtest/gtest.h>

#include "Map.h"
#include "Mapcontrol.h"
#include "Mapobject.h"
#include "Settings.h"

namespace {

class TileSpecs : public ::testing::Test {
protected:
    TileSpecs()
    {
        // no maps folder here: every map loads empty (width 0, no tile bits); map 1 becomes a 10 x 10 map with one
        // special tile at (3, 4)
        MapItem& map = maps_.maps.at(0);
        map = MapItem(1, 10, 10);
        map.tile_specs.push_back(MapObject(3, 4, 7));
        maps_.SetTileBits(&map, 3, 4, 2);
    }

    Settings settings_;
    MapContainer maps_{&settings_};
};

} // namespace

TEST_F(TileSpecs, ASpecialTileInsideTheMapIsFound)
{
    EXPECT_EQ(maps_.GetTileSpecValueAt(1, 3, 4), 7);
    EXPECT_EQ(maps_.GetTileSpecValueAt(1, 4, 4), -1);
}

TEST_F(TileSpecs, ATilePastTheMapsBitsIsNotSpecial)
{
    EXPECT_EQ(maps_.GetTileSpecValueAt(1, 252, 252), -1); // a sit request's largest coordinates
    EXPECT_EQ(maps_.GetTileSpecValueAt(1, 0, 10), -1);    // the row below the last (a locker next to the edge)
    EXPECT_EQ(maps_.GetTileSpecValueAt(2, 5, 5), -1);     // an empty map has no bits at all
}
