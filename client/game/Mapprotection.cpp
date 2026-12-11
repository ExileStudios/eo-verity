#include <vcl.h>
#pragma hdrstop

#include "Mapprotection.h"
#include "Tmainform.h"
#include "Pathfinder.h"
#include "DrawRate.h"
#include "QuestWarp.h"
#include "MapName.h"
#include <fstream.h>
#include <stdlib.h>
#pragma package(smart_init)

// An empty map with no view centre, no scrolling and no warp in progress.
MapController::MapController()
{
    ClearMap();
    path_finder = new PathFinder();
    warp_pending = false;
    loading_map = false;
    trap_reveal_timer = 0;
    tile_frame = 0;
    has_animated_tiles = false;
    height = 0;
    width = 0;
    center_x = 0;
    center_y = 0;
    cursor_x = 0;
    cursor_y = 0;
    scroll_requested = false;
    scrolling = false;
    scroll_direction = FacingDirection_Down;
    scroll_step = 0;
    state_flag = false;
    item_use_restricted = false;
    cursor_moved = true;
    cursor_update_pending = false;
    action_blocked = false;
    frozen = false;
    map_request_pending = false;
    loading_map = false;
    warp_timeout = 0;
    warp_delay = 0;
    map_data = "";
}

// Steps the four-frame tile animation and asks for a redraw when the trap reveal ends or a tile animated.
void MapController::AdvanceTileFrame()
{
    tile_frame++;
    if (tile_frame > 3)
        tile_frame = 0;
    if (trap_reveal_timer > 0)
    {
        trap_reveal_timer--;
        if (!trap_reveal_timer)
            MainForm->redraw_needed = true;
    }
    if (has_animated_tiles)
    {
        has_animated_tiles = false;
        MainForm->redraw_needed = true;
    }
}

// The map's name from its file, cut at the first 0xFF filler; empty when the file is not a map.
String MapController::ReadMapName(int map_number)
{
    int file;
    int size;
    char *buffer;
    String map_name = "";
    String data;
    try
    {
        data = IntToStr(map_number);
        for (int length = data.Length(); length <= 4; length++)
            data.Insert("0", 0);
        data.Insert("./maps/", 0);
        data.Insert(".emf", data.Length() + 1);
        file = FileOpen(data.c_str(), fmOpenRead);
        size = FileSeek(file, 0, 2);
        FileSeek(file, 0, 0);
        buffer = new char[size + 1];
        FileRead(file, buffer, size);
        FileClose(file);
        data = buffer;
        file_size = size;
        data.SetLength(size);
        delete[] buffer;
        if (data[1] != 'E' || data[2] != 'M' || data[3] != 'F')
            return "";
        String header = MainForm->net_client->DeobfuscateString(data.SubString(8, 24));
        map_name = VerityMapNameField(header, 16); // verity: A045, all 24 with fixes.mapNameFull
        for (int i = 1; i <= map_name.Length(); i++)
        {
            if ((unsigned char)map_name[i] == 255)
            {
                map_name = map_name.SubString(1, i - 1);
                break;
            }
        }
    }
    catch (...)
    {
    }
    return map_name;
}

// Reads the checksum and size of the local map file, for comparison with the ones the server sends.
void MapController::ReadMapChecksum(int map_number)
{
    String data;
    int file;
    int size;
    char *FileHandle;
    try
    {
        data = IntToStr(map_number);
        for (int length = data.Length(); length <= 4; length++)
            data.Insert("0", 0);
        data.Insert("./maps/", 0);
        data.Insert(".emf", data.Length() + 1);
        file = FileOpen(data.c_str(), fmOpenRead);
        size = FileSeek(file, 0, 2);
        FileSeek(file, 0, 0);
        FileHandle = new char[size + 1];
        FileRead(file, FileHandle, size);
        FileClose(file);
        data = FileHandle;
        file_size = size;
        data.SetLength(size);
        delete[] FileHandle;
        if (data[1] != 'E' || data[2] != 'M' || data[3] != 'F')
        {
            checksum_high = 0;
            checksum_low = 0;
            return;
        }
        checksum_high = MainForm->net_client->DecodeNumber(data.SubString(4, 2));
        checksum_low = MainForm->net_client->DecodeNumber(data.SubString(6, 2));
    }
    catch (...)
    {
    }
}

// Writes the downloaded map data to the map's file.
void MapController::SaveMapFile(int map_number)
{
    int i;
    String lpFileName = IntToStr(map_number);
    for (i = lpFileName.Length(); i <= 4; i++)
        lpFileName.Insert("0", 0);
    lpFileName.Insert("./maps/", 0);
    lpFileName.Insert(".emf", lpFileName.Length() + 1);
    std::ofstream handle;
    handle.open(lpFileName.c_str(), std::ios::binary);
    handle << map_data.c_str();
    handle.close();
}

// Loads a map file into the tile layers and object lists, then starts or stops the map's music.
// The file is a 46-byte header, then sections in order: a skipped block of 8-byte records, doors, chests,
// tile specs, warps, nine tile layers, and the signs when any bytes are left.
// Header fields by position: 1-3 the file mark, 4-7 the checksum, 8-31 the name, 32 the map type,
// 33 an attribute, 34-35 the music and its mode, 36-37 the ambient sound, 38-39 the width and height,
// 40-41 the fill tile, 42 the minimap setting and 43 the item setting.
void MapController::LoadMap(int map_number)
{
    int hFile;
    DWORD nNumberOfBytesToRead;
    char *FileHandle;
    int spec_y = 0;
    int spec_x = 0;
    String data;
    try
    {
        data = IntToStr(map_number);
        loaded_map_id = map_number;
        for (int i = data.Length(); i <= 4; i++)
            data.Insert("0", 0);
        int count;
        int row_count;
        data.Insert("./maps/", 0);
        data.Insert(".emf", data.Length() + 1);
        hFile = FileOpen(data.c_str(), fmOpenRead);
        nNumberOfBytesToRead = FileSeek(hFile, 0, 2);
        FileSeek(hFile, 0, 0);
        FileHandle = new char[nNumberOfBytesToRead + 1];
        FileRead(hFile, FileHandle, nNumberOfBytesToRead);
        FileClose(hFile);
        data = FileHandle;
        data.SetLength(nNumberOfBytesToRead);
        delete[] FileHandle;
        if (data[1] != 'E' || data[2] != 'M' || data[3] != 'F')
            return;
        String header = MainForm->net_client->DeobfuscateString(data.SubString(8, 24));
        name = VerityMapNameField(header, 16); // verity: A045, all 24 with fixes.mapNameFull
        map_type = MainForm->net_client->DecodeNumber(data.SubString(32, 1));
        map_attribute = MainForm->net_client->DecodeNumber(data.SubString(33, 1));
        music_id = MainForm->net_client->DecodeNumber(data.SubString(34, 1));
        music_mode = MainForm->net_client->DecodeNumber(data.SubString(35, 1));
        ambient_sound = MainForm->net_client->DecodeNumber(data.SubString(36, 2));
        width = MainForm->net_client->DecodeNumber(data.SubString(38, 1));
        height = MainForm->net_client->DecodeNumber(data.SubString(39, 1));
        int fill_tile = MainForm->net_client->DecodeNumber(data.SubString(40, 2));
        int minimap_setting = MainForm->net_client->DecodeNumber(data.SubString(42, 1));
        int item_setting = MainForm->net_client->DecodeNumber(data.SubString(43, 1));
        int trailing_header_value = MainForm->net_client->DecodeNumber(data.SubString(46, 1));
        for (int j = 1; j <= name.Length(); j++)
        {
            if ((unsigned char)name[j] == 255)
            {
                name = name.SubString(1, j - 1);
                break;
            }
        }
        ClearMap();
        for (int k = 0; k <= 249; k++)
        {
            for (int m = 0; m <= 249; m++)
                ground_tiles[k][m] = fill_tile;
        }
        if (!minimap_setting)
            minimap_disabled = true;
        else
            minimap_disabled = false;
        if (!item_setting)
            item_use_restricted = true;
        else
            item_use_restricted = false;
        data.Delete(1, 46);
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 8 * count + 1);
        // Doors: x, y and a two-byte key.
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int n = 0; n < count; n++)
        {
            int door_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            int door_y = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            int door_key = MainForm->net_client->DecodeNumber(data.SubString(3, 2));
            AddDoor(door_x, door_y, door_key);
            data.Delete(1, 4);
        }
        // Chests: x, y and a two-byte key in a twelve-byte record.
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int ii = 0; ii < count; ii++)
        {
            int chest_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            int chest_y = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            int chest_key = MainForm->net_client->DecodeNumber(data.SubString(3, 2));
            SetChestKey(chest_x, chest_y, chest_key);
            data.Delete(1, 12);
        }
        // Spec rows: y and a count, then x and spec pairs.
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int jj = 0; jj < count; jj++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int kk = 0; kk < row_count; kk++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                int spec = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
                if (!spec)
                {
                    blocked[spec_x][spec_y] = true; has_tile_spec[spec_x][spec_y] = false;
                }
                // A spec is stored one lower than in the file.
                if (spec > 0 && spec <= 16)
                {
                    objects[spec_x][spec_y] = 0; has_tile_spec[spec_x][spec_y] = true;
                    SetTileSpec(spec_x, spec_y, spec - 1);
                    if (spec == 8)
                        AddDoor(spec_x, spec_y, 0);
                }
                if (spec == 18)
                {
                    blocked[spec_x][spec_y] = true;
                    has_tile_spec[spec_x][spec_y] = false;
                    minimap_mask[spec_x][spec_y] = 1;
                }
                if (spec == 19)
                    minimap_mask[spec_x][spec_y] = 2;
                if (spec > 19 && spec <= 28)
                {
                    objects[spec_x][spec_y] = 0; has_tile_spec[spec_x][spec_y] = true;
                    SetTileSpec(spec_x, spec_y, spec - 1);
                }
                if (spec >= 29 && spec <= 36)
                    SetTileSpec(spec_x, spec_y, spec - 1);
                data.Delete(1, 2);
            }
        }
        // Warp rows: y and a count, then eight-byte records.
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int mm = 0; mm < count; mm++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int nn = 0; nn < row_count; nn++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                // A warp record: x, map, destination x and y, level, door.
                int warp_door = MainForm->net_client->DecodeNumber(data.SubString(7, 2));
                blocked[spec_x][spec_y] = false; has_tile_spec[spec_x][spec_y] = false;
                AddWarp(spec_x, spec_y, MainForm->net_client->DecodeNumber(data.SubString(2, 2)),
                    MainForm->net_client->DecodeNumber(data.SubString(6, 1)),
                    MainForm->net_client->DecodeNumber(data.SubString(4, 1)),
                    MainForm->net_client->DecodeNumber(data.SubString(5, 1)));
                if (warp_door > 0)
                {
                    has_tile_spec[spec_x][spec_y] = true;
                    if (warp_door == 1)
                        AddDoor(spec_x, spec_y, 0);
                    else
                        AddDoor(spec_x, spec_y, warp_door);
                    SetTileSpec(spec_x, spec_y, TileSpec_Door);
                }
                data.Delete(1, 8);
            }
        }
        // Each tile layer: y and a count, then x and a two-byte graphic.
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int ground_row = 0; ground_row < count; ground_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int ground_column = 0; ground_column < row_count; ground_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                ground_tiles[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int object_row = 0; object_row < count; object_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int object_column = 0; object_column < row_count; object_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                objects[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int mask_row = 0; mask_row < count; mask_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int mask_column = 0; mask_column < row_count; mask_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                masks[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int wall_row = 0; wall_row < count; wall_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int wall_column = 0; wall_column < row_count; wall_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                walls[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int next_row_wall_row = 0; next_row_wall_row < count; next_row_wall_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int next_row_wall_column = 0; next_row_wall_column < row_count; next_row_wall_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                walls_next_row[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int top_row = 0; top_row < count; top_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int top_column = 0; top_column < row_count; top_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                top_tiles[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int overlay_row = 0; overlay_row < count; overlay_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int overlay_column = 0; overlay_column < row_count; overlay_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                overlay_tiles[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int blend_row = 0; blend_row < count; blend_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int blend_column = 0; blend_column < row_count; blend_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                blend_tiles[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
        data.Delete(1, 1);
        for (int top_mask_row = 0; top_mask_row < count; top_mask_row++)
        {
            spec_y = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            row_count = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
            data.Delete(1, 2);
            for (int top_mask_column = 0; top_mask_column < row_count; top_mask_column++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                top_masks[spec_x][spec_y] = MainForm->net_client->DecodeNumber(data.SubString(2, 2));
                data.Delete(1, 3);
            }
        }
        // Signs: x, y, a two-byte length and the encoded text.
        if (data.Length() > 0)
        {
            count = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
            data.Delete(1, 1);
            for (int sign_index = 0; sign_index < count; sign_index++)
            {
                spec_x = MainForm->net_client->DecodeNumber(data.SubString(1, 1));
                spec_y = MainForm->net_client->DecodeNumber(data.SubString(2, 1));
                int sign_length = MainForm->net_client->DecodeNumber(data.SubString(3, 2));
                data.Delete(1, 4);
                String sign_text = MainForm->net_client->DeobfuscateString(data.SubString(1, sign_length));
                data.Delete(1, sign_length);
                AddSign(spec_x, spec_y, sign_text);
            }
        }
        if (music_id > 0)
        {
            // Modes 0 and 3 change the music only when it differs or has stopped.
            if (((music_mode == MusicMode_OnceOnChange) || music_mode == MusicMode_LoopOnChange) && (music_id != playing_music_id || !MainForm->sfx->IsMusicPlaying()))
            {
                MainForm->sfx->QueueMusic(music_id);
                playing_music_id = music_id;
            }
            // Modes 1 and 4 always restart the music.
            if (music_mode == MusicMode_OnceRestart || music_mode == MusicMode_LoopRestart)
            {
                MainForm->sfx->QueueMusic(music_id);
                playing_music_id = music_id;
            }
            // Modes 2 and 5 play only into silence.
            if ((music_mode == MusicMode_OnceIfSilent || music_mode == MusicMode_LoopIfSilent) &&
                !MainForm->sfx->IsMusicPlaying())
            {
                MainForm->sfx->QueueMusic(music_id);
                playing_music_id = music_id;
            }
        }
        else
        {
            if (music_mode >= MusicMode_Stop)
                MainForm->sfx->StopMusic();
            music_mode = MusicMode_OnceOnChange;
        }
        if (music_mode >= MusicMode_Stop)
        {
            MainForm->sfx->StopMusic();
            music_mode = MusicMode_OnceOnChange;
        }
    }
    catch (...)
    {
    }
}

// Whether the tile is inside the map and is blocked or holds a tile spec.
bool MapController::IsWallOrSpecTile(int x, int y)
{
    bool solid = false;
    if (x >= 0 && y >= 0 && x <= width && y <= height && (blocked[x][y] || has_tile_spec[x][y]))
        solid = true;
    return solid;
}

// Whether the tile can not be walked on; a spec tile is open only when its spec is an open door or 11.
char MapController::IsBlocked(int x, int y)
{
    char tile_blocked = false;
    if (x >= 0 && y >= 0 && x <= width && y <= height)
    {
        if (blocked[x][y])
            tile_blocked = true;
        if (has_tile_spec[x][y])
        {
            tile_blocked = true;
            for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
            {
                if (x == it->x && y == it->y)
                {
                    if (it->spec == TileSpec_OpenDoor || it->spec == TileSpec_Passable)
                    {
                        tile_blocked = false;
                        break;
                    }
                    break;
                }
            }
        }
    }
    return tile_blocked;
}

// Sets the key of the chest on the tile, adding the chest when there is none.
void MapController::SetChestKey(int x, int y, int key)
{
    char found = false;
    for (vector<MapObject>::iterator it = chest_keys.begin(); it != chest_keys.end(); it++)
    {
        if (x == it->x && y == it->y)
        {
            it->spec = key;
            found = true;
            break;
        }
    }
    if (!found)
    {
        MapObject handle(x, y, key);
        chest_keys.insert(chest_keys.end(), handle);
    }
}

// Shows the closed door on the tile as open, starts its close timer and marks its tile spec as an open door.
// The open graphic is the one after the closed graphic, on the wall layer the door is drawn on.
void MapController::OpenDoor(int x, int y)
{
    char door_found = false;
    vector<MapDoor>::iterator it;
    for (it = doors.begin(); it != doors.end(); it++)
    {
        if (it->x == x && it->y == y && !it->open)
        {
            int closed_graphic = 0;
            door_found = true;
            if (walls[x][y] > 0)
            {
                closed_graphic = walls[x][y];
                walls[x][y]++;
                MainForm->gfx->walls->LoadGraphicNow(walls[x][y]);
                MainForm->redraw_needed = true;
            }
            else
            {
                if (walls_next_row[x][y] > 0)
                {
                    closed_graphic = walls_next_row[x][y];
                    walls_next_row[x][y]++;
                    MainForm->gfx->walls->LoadGraphicNow(walls_next_row[x][y]);
                    MainForm->redraw_needed = true;
                }
            }
            it->close_timer = 24;
            it->open = true;
            if (it->closed_graphic <= 0)
                it->closed_graphic = closed_graphic;
            break;
        }
    }
    if (door_found)
    {
        vector<MapObject>::iterator it;
        for (it = tile_specs.begin(); it != tile_specs.end(); it++)
        {
            if (it->x == x && it->y == y && it->spec == TileSpec_Door)
            {
                it->spec = TileSpec_OpenDoor;
                return;
            }
        }
    }
}

// Adds a door on the tile, or sets the key of the door already there.
void MapController::AddDoor(int x, int y, int key)
{
    char found = false;
    for (vector<MapDoor>::iterator it = doors.begin(); it != doors.end(); it++)
    {
        if (x == it->x && y == it->y)
        {
            if (key > 0)
                it->key = key;
            found = true;
            break;
        }
    }
    if (!found)
    {
        MapDoor handle(x, y, key);
        doors.insert(doors.end(), handle);
    }
}

void MapController::SetTileSpec(int x, int y, int spec)
{
    MapObject handle(x, y, spec);
    tile_specs.insert(tile_specs.end(), handle);
}

void MapController::AddWarp(int x, int y, int dest_map, int level_required, int dest_x, int dest_y)
{
    MapWarp handle(x, y, dest_map, level_required, dest_x, dest_y);
    warps.insert(warps.end(), handle);
}

void MapController::AddSign(int x, int y, String text)
{
    MapSign handle(x, y, text);
    signs.insert(signs.end(), handle);
}

void MapController::SetWarpTimeoutAction(int action)
{
    warp_timeout_action = action;
}

void MapController::StartWarpTimeout()
{
    warp_timeout = 20;
}

void MapController::StopWarpTimeout()
{
    warp_timeout = 0;
}

void MapController::ClearTileObjects()
{
    int unused_int;
    int second_unused_int;
    int third_unused_int;
    int fourth_unused_int;
    int fifth_unused_int;
    tile_specs.clear();
    chest_keys.clear();
    doors.clear();
}

void MapController::ClearSigns()
{
    signs.clear();
}

// The text of the sign under the screen point, or empty.
// Tiles lie on a diamond grid: a step in x moves right and down, a step in y moves left and down.
String MapController::FindSignTextAt(int x, int y)
{
    int screen_y;
    String text = "";
    for (vector<MapSign>::iterator it = signs.begin(); it != signs.end(); it++)
    {
        int screen_x = TILE_HALF_WIDTH * it->x - TILE_HALF_WIDTH * it->y + MainForm->map->GetScrollOffsetX() + 310;
        screen_y = TILE_HALF_HEIGHT * it->x + TILE_HALF_HEIGHT * it->y + MainForm->map->GetScrollOffsetY() + 102;
        if (screen_x - 12 <= x && screen_x + 23 >= x && screen_y <= y && screen_y + 62 >= y)
        {
            text = it->text;
            break;
        }
    }
    return text;
}

// The tile of the locker under the screen point, or -1, -1.
Windows::TPoint MapController::FindLockerAt(int x, int y)
{
    TPoint tile;
    int screen_x;
    int screen_y;
    tile.x = -1;
    tile.y = -1;
    for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
    {
        if (it->spec != TileSpec_Locker)
            continue;
        screen_x = TILE_HALF_WIDTH * it->x - TILE_HALF_WIDTH * it->y + MainForm->map->GetScrollOffsetX() + 310;
        screen_y = TILE_HALF_HEIGHT * it->x + TILE_HALF_HEIGHT * it->y + MainForm->map->GetScrollOffsetY() + 102;
        if (screen_x - 15 <= x && screen_x + 28 >= x && screen_y - 16 <= y && screen_y + 67 >= y)
        {
            tile.x = it->x;
            tile.y = it->y;
            break;
        }
    }
    return tile;
}

// The tile of the chest under the screen point, or -1, -1.
Windows::TPoint MapController::FindChestAt(int x, int y)
{
    TPoint tile;
    int screen_x;
    int screen_y;
    tile.x = -1;
    tile.y = -1;
    for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
    {
        if (it->spec != TileSpec_Chest)
            continue;
        screen_x = TILE_HALF_WIDTH * it->x - TILE_HALF_WIDTH * it->y + MainForm->map->GetScrollOffsetX() + 310;
        screen_y = TILE_HALF_HEIGHT * it->x + TILE_HALF_HEIGHT * it->y + MainForm->map->GetScrollOffsetY() + 102;
        if (screen_x - 12 <= x && screen_x + 25 >= x && screen_y + 16 <= y && screen_y + 67 >= y)
        {
            tile.x = it->x;
            tile.y = it->y;
            break;
        }
    }
    return tile;
}

// The tile of the board under the screen point, or -1, -1.
Windows::TPoint MapController::FindBoardAt(int x, int y)
{
    TPoint tile;
    unsigned short spec;
    int screen_x;
    int screen_y;
    tile.x = -1;
    tile.y = -1;
    for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
    {
        spec = it->spec;
        if (spec >= 19 && spec <= 26)
        {
            screen_x = TILE_HALF_WIDTH * it->x - TILE_HALF_WIDTH * it->y + MainForm->map->GetScrollOffsetX() + 310;
            screen_y = TILE_HALF_HEIGHT * it->x + TILE_HALF_HEIGHT * it->y + MainForm->map->GetScrollOffsetY() + 102;
            if (screen_x - 18 <= x && screen_x + 33 >= x && screen_y - 10 <= y && screen_y + 66 >= y)
            {
                tile.x = it->x;
                tile.y = it->y;
                break;
            }
        }
    }
    return tile;
}

// The tile of the jukebox under the screen point, or -1, -1.
Windows::TPoint MapController::FindJukeboxAt(int x, int y)
{
    TPoint tile;
    int screen_x;
    int screen_y;
    tile.x = -1;
    tile.y = -1;
    for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
    {
        if (it->spec != TileSpec_Jukebox)
            continue;
        screen_x = TILE_HALF_WIDTH * it->x - TILE_HALF_WIDTH * it->y + MainForm->map->GetScrollOffsetX() + 310;
        screen_y = TILE_HALF_HEIGHT * it->x + TILE_HALF_HEIGHT * it->y + MainForm->map->GetScrollOffsetY() + 102;
        if (screen_x - 18 <= x && screen_x + 33 >= x && screen_y - 10 <= y && screen_y + 66 >= y)
        {
            tile.x = it->x;
            tile.y = it->y;
            break;
        }
    }
    return tile;
}

// The tile of the closed door under the screen point, or -1, -1.
Windows::TPoint MapController::FindDoorAt(int x, int y)
{
    TPoint tile;
    int screen_x;
    int screen_y;
    tile.x = -1;
    tile.y = -1;
    for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
    {
        if (it->spec != TileSpec_Door)
            continue;
        screen_x = TILE_HALF_WIDTH * it->x - TILE_HALF_WIDTH * it->y + MainForm->map->GetScrollOffsetX() + 310;
        screen_y = TILE_HALF_HEIGHT * it->x + TILE_HALF_HEIGHT * it->y + MainForm->map->GetScrollOffsetY() + 102;
        if (screen_x - 22 <= x && screen_x + 35 >= x && screen_y - 56 <= y && screen_y + 67 >= y)
        {
            tile.x = it->x;
            tile.y = it->y;
            break;
        }
    }
    return tile;
}

// The level a warp on the tile needs, or -1 when there is no warp.
int MapController::GetWarpLevel(int x, int y)
{
    int level = -1;
    vector<MapWarp>::iterator it;
    for (it = warps.begin(); it != warps.end(); it++)
    {
        if (x == it->x && y == it->y)
        {
            level = it->level_required;
            break;
        }
    }
    return level;
}

// The chair spec of the tile, or -1 when it holds no chair.
int MapController::GetChairSpec(int x, int y)
{
    int spec = -1;
    if (has_tile_spec[x][y])
    {
        for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
        {
            if (x == it->x && y == it->y)
            {
                if (it->spec <= TileSpec_ChairAnySide)
                    spec = it->spec;
            }
        }
    }
    return spec;
}

// The key of the chest on the tile, or -1.
int MapController::GetChestKey(int x, int y)
{
    int key = -1;
    vector<MapObject>::iterator it;
    for (it = chest_keys.begin(); it != chest_keys.end(); it++)
    {
        if (x == it->x && y == it->y)
        {
            key = it->spec;
            break;
        }
    }
    return key;
}

// The key of the door on the tile, or -1.
int MapController::GetDoorKey(int x, int y)
{
    int key = -1;
    vector<MapDoor>::iterator it;
    for (it = doors.begin(); it != doors.end(); it++)
    {
        if (x == it->x && y == it->y)
        {
            key = it->key;
            break;
        }
    }
    return key;
}

// Whether a trap tile is a few steps from the view centre, counting steps along the grid.
char MapController::IsNearTrap()
{
    char is_near;
    int unused_int;
    int dx;
    int dy;
    is_near = 0;
    for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
    {
        if (it->spec != TileSpec_Trap)
            continue;
        dx = abs(it->x - GetCenterX());
        dy = abs(it->y - GetCenterY());
        if (dx + dy < 7)
            is_near = 1;
    }
    return is_near;
}

// The tile spec on the tile, or -1.
int MapController::GetTileSpec(int x, int y)
{
    int spec = -1;
    vector<MapObject>::iterator it;
    for (it = tile_specs.begin(); it != tile_specs.end(); it++)
    {
        if (x == it->x && y == it->y)
        {
            spec = it->spec;
            break;
        }
    }
    return spec;
}

// The spec of the tile when the player can use it from the current tile, or -1.
unsigned int MapController::GetUsableTileSpec(int x, int y)
{
    unsigned int spec;
    int player_x;
    int player_y;
    unsigned short spec_above;
    unsigned short spec_right;
    unsigned short spec_left;
    unsigned short spec_below;
    spec = -1;
    if (has_tile_spec[x][y])
    {
        for (vector<MapObject>::iterator it = tile_specs.begin(); it != tile_specs.end(); it++)
        {
            if (x == it->x && it->y == y)
            {
                if (it->spec <= TileSpec_ChairAnySide)
                {
                    player_x = MainForm->players->GetX(MainForm->net_client->GetPlayerId());
                    player_y = MainForm->players->GetY(MainForm->net_client->GetPlayerId());
                    spec_above = it->spec;
                    if ((!spec_above || spec_above == TileSpec_ChairYHighXHigh || spec_above == TileSpec_ChairAnySide) && player_x == it->x &&
                        it->y == player_y - 1)
                        spec = it->spec;
                    spec_right = it->spec;
                    if ((spec_right == TileSpec_ChairXLow || spec_right == TileSpec_ChairXLowYLow || spec_right == TileSpec_ChairAnySide) && it->x == player_x + 1 &&
                        player_y == it->y)
                        spec = it->spec;
                    spec_left = it->spec;
                    if ((spec_left == TileSpec_ChairXHigh || spec_left == TileSpec_ChairYHighXHigh || spec_left == TileSpec_ChairAnySide) && it->x == player_x - 1 &&
                        player_y == it->y)
                        spec = it->spec;
                    spec_below = it->spec;
                    if ((spec_below == TileSpec_ChairYLow || spec_below == TileSpec_ChairXLowYLow || spec_below == TileSpec_ChairAnySide) && player_x == it->x &&
                        it->y == player_y + 1)
                    {
                        spec = it->spec;
                        break;
                    }
                    break;
                }
                spec = it->spec;
                break;
            }
        }
    }
    return spec;
}

void MapController::ClearWarps()
{
    warps.clear();
}

MapController::~MapController()
{
    ClearMap();
}

char MapController::ConsumeCursorMoved()
{
    char moved = cursor_moved;
    cursor_moved = false;
    return moved;
}

// Works out the tile under the screen point from the view centre and notes when it changed.
void MapController::UpdateCursorTile(int screen_x, int screen_y)
{
    int shifted_x;
    int shifted_y = screen_y + 640;
    shifted_x = screen_x + 620;
    int tile_offset_y = (shifted_y + 4 - shifted_x / 2) / 32;
    int tile_offset_x = (shifted_y - -shifted_x / 2) / 32;
    cursor_x = center_x + tile_offset_x - 39;
    cursor_y = center_y + tile_offset_y - 10;
    if (cursor_x != last_cursor_x || cursor_y != last_cursor_y)
        cursor_moved = true;
    last_cursor_x = cursor_x;
    last_cursor_y = cursor_y;
}

int MapController::GetCursorX()
{
    return cursor_x;
}

int MapController::GetCursorY()
{
    return cursor_y;
}

// One step of the map's timers: the path marker, the brief action block, door closing, the warp delay
// and timeout, and the scrolling of the view.
void MapController::Animate()
{
    int player_x;
    int player_y;
    int nearest;
    int dx;
    MapObject *spec_it;
    int dy;
    int door_graphic;
    if (path_marker_shown)
    {
        MainForm->redraw_needed = true;
        path_marker_timer--;
        if (path_marker_timer <= 0)
            path_marker_shown = false;
    }
    if (action_block_tick)
        action_block_tick = false;
    else
        action_blocked = false;
    if (ambient_sound > 0)
    {
        vector<MapObject>::iterator it;
        player_x = MainForm->players->GetX(MainForm->net_client->GetPlayerId());
        player_y = MainForm->players->GetY(MainForm->net_client->GetPlayerId());
        nearest = 26;
        for (it = tile_specs.begin(); it != tile_specs.end(); it++)
        {
            if (it->spec != TileSpec_AmbientSource)
                continue;
            dx = abs(player_x - it->x);
            dy = abs(player_y - it->y);
            if (nearest > dx + dy)
                nearest = dx + dy;
        }
        if (nearest < 25)
            MainForm->sfx->PlayAmbientSound(ambient_sound, nearest);
        else
            MainForm->sfx->FadeOutAmbientSound();
    }
    else
        MainForm->sfx->FadeOutAmbientSound();
    vector<MapDoor>::iterator it;
    for (it = doors.begin(); it != doors.end(); it++)
    {
        if (!it->open)
            continue;
        it->close_timer--;
        if (it->close_timer <= 0)
        {
            int door_x = it->x;
            int door_y = it->y;
            door_graphic = it->closed_graphic;
            if (door_graphic > 0)
            {
                if (walls[door_x][door_y] > 0)
                    walls[door_x][door_y] = door_graphic;
                else if (walls_next_row[door_x][door_y] > 0)
                    walls_next_row[door_x][door_y] = door_graphic;
            }
            for (vector<MapObject>::iterator tile_spec = tile_specs.begin(); tile_spec != tile_specs.end(); tile_spec++)
            {
                if (door_x == tile_spec->x && tile_spec->y == door_y && tile_spec->spec == TileSpec_OpenDoor)
                    tile_spec->spec = TileSpec_Door;
            }
            if (MainForm->net_client->IsInSoundRange(door_x, door_y, MainForm->map->GetCenterX(),
                MainForm->map->GetCenterY()))
                MainForm->sfx->PlaySfx(SfxSound_DoorClose);
            it->closed_graphic = 0;
            it->open = false;
            MainForm->redraw_needed = true;
            break;
        }
    }
    if (warp_delay > 0)
    {
        warp_delay--;
        if (!warp_delay)
        {
            warp_delay--;
            AcceptPendingWarp();
        }
    }
    if (warp_timeout > 0 && warp_delay <= 0)
    {
        warp_timeout--;
        if (!warp_timeout)
        {
            warp_timeout--;
            if (warp_timeout_action == WarpTimeoutAction_AcceptWarp)
                AcceptPendingWarp();
            if (warp_timeout_action == WarpTimeoutAction_ConfirmWarp)
            {
                String request = MainForm->net_client->EncodeNumber(map_id, 2);
                request = request + MainForm->net_client->EncodeNumber(warp_session_id, 2);
                MainForm->net_client->SendPacket(AC_CONFIRM, OP_MAP, request);
            }
        }
    }
    if (scroll_requested)
    {
        scroll_requested = false;
        scrolling = true;
        scroll_step = 1;
        if (scroll_direction == FacingDirection_Down)
            center_y++;
        if (scroll_direction == FacingDirection_Right)
            center_x++;
        if (scroll_direction == FacingDirection_Up)
            center_y--;
        if (scroll_direction == FacingDirection_Left)
            center_x--;
    }
    if (IsScrolling())
    {
        if (GetScrollDirection() == FacingDirection_Left)
        {
            scroll_offset_x = 0 - (32 * center_x + 32 - 8 * GetScrollStep()) + 32 * center_y;
            scroll_offset_y = 0 - (16 * center_x + 16 - 4 * GetScrollStep()) - 16 * center_y;
        }
        if (GetScrollDirection() == FacingDirection_Up)
        {
            scroll_offset_x = 32 * center_y + 32 - 8 * GetScrollStep() + (0 - 32 * center_x);
            scroll_offset_y = 0 - 16 * center_x - (16 * center_y + 16 - 4 * GetScrollStep());
        }
        if (GetScrollDirection() == FacingDirection_Right)
        {
            scroll_offset_x = 0 - (8 * GetScrollStep() + 32 * center_x - 32) + 32 * center_y;
            scroll_offset_y = 0 - (4 * GetScrollStep() + 16 * center_x - 16) - 16 * center_y;
        }
        if (!GetScrollDirection())
        {
            scroll_offset_x = 8 * GetScrollStep() + 32 * center_y + (0 - 32 * center_x) - 32;
            scroll_offset_y = 0 - 16 * center_x - (4 * GetScrollStep() + 16 * center_y - 16);
        }
        if (scroll_step <= 3)
        {
            scroll_step++;
            cursor_moved = true;
        }
        else
        {
            scroll_step = 0;
            scrolling = false;
            AcceptPendingWarp();
        }
    }
    else
    {
        if (cursor_update_pending)
        {
            cursor_update_pending = false;
            cursor_moved = true;
            UpdateCursorTile(Mouse->CursorPos.x, Mouse->CursorPos.y);
        }
        scroll_offset_x = 0 - 32 * center_x + 32 * center_y;
        scroll_offset_y = 0 - 16 * center_x - 16 * center_y;
    }
    VerityScrollPassed(scroll_offset_x, scroll_offset_y);
}

// Acts on the warp the server sent: accepts it, or asks for the map first when the local file is not the same.
// The warp data starts with its type. Type 1 carries the map and the session.
// Type 2 carries the map, the checksum, the file size and the session.
void MapController::AcceptPendingWarp()
{
    if (map_data.Length() > 1)
    {
        int warp_type = MainForm->net_client->DecodeNumber(map_data.SubString(1, 1));
        if (warp_type == 1)
        {
            SetWarpTimeoutAction(WarpTimeoutAction_AcceptWarp);
            int warp_map_id = MainForm->net_client->DecodeNumber(map_data.SubString(2, 2));
            int session_id = MainForm->net_client->DecodeNumber(map_data.SubString(4, 2));
            map_id = warp_map_id;
            warp_session_id = session_id;
            map_data = "";
            warp_pending = true;
            FreezePlayer();
            String accept_data = MainForm->net_client->EncodeNumber(warp_map_id, 2);
            accept_data = accept_data + MainForm->net_client->EncodeNumber(session_id, 2);
            VerityWarpAccepted(); // A043: a quest dialog open now dies with the accept
            if (warp_map_id > 0)
                MainForm->net_client->SendPacket(AC_CONFIRM, OP_MAP, accept_data);
        }
        if (warp_type == 2)
        {
            SetWarpTimeoutAction(WarpTimeoutAction_AcceptWarp);
            int new_map_id = MainForm->net_client->DecodeNumber(map_data.SubString(2, 2));
            int server_checksum_high = MainForm->net_client->DecodeNumber(map_data.SubString(4, 2));
            int server_checksum_low = MainForm->net_client->DecodeNumber(map_data.SubString(6, 2));
            int server_file_size = MainForm->net_client->DecodeNumber(map_data.SubString(8, 3));
            int new_session_id = MainForm->net_client->DecodeNumber(map_data.SubString(11, 2));
            map_id = new_map_id;
            warp_session_id = new_session_id;
            map_file_size = server_file_size;
            map_data = "";
            ReadMapChecksum(new_map_id);
            if (checksum_high == server_checksum_high && checksum_low == server_checksum_low &&
                file_size == server_file_size)
            {
                warp_pending = true;
                FreezePlayer();
                String map_accept_data = MainForm->net_client->EncodeNumber(new_map_id, 2);
                map_accept_data = map_accept_data + MainForm->net_client->EncodeNumber(new_session_id, 2);
                VerityWarpAccepted(); // A043
                if (new_map_id > 0)
                    MainForm->net_client->SendPacket(AC_CONFIRM, OP_MAP, map_accept_data);
            }
            else
            {
                StopWarpTimeout();
                MainForm->edits->caret_enabled = false;
                warp_pending = true;
                loading_map = true;
                map_request_pending = true;
                FreezePlayer();
            }
        }
    }
}

int MapController::GetScrollOffsetX()
{
    return VerityDrawnScroll(scroll_offset_x, 0);
}

int MapController::GetScrollOffsetY()
{
    return VerityDrawnScroll(scroll_offset_y, 1);
}

// Empties every tile layer and the doors, chests, tile specs, warps and signs.
void MapController::ClearMap()
{
    for (int i = 0; i <= 249; i++)
    {
        for (int j = 0; j <= 249; j++)
        {
            ground_tiles[i][j] = 0;
            walls[i][j] = 0;
            walls_next_row[i][j] = 0;
            objects[i][j] = 0;
            masks[i][j] = 0;
            top_tiles[i][j] = 0;
            overlay_tiles[i][j] = 0;
            blend_tiles[i][j] = 0;
            top_masks[i][j] = 0;
            blocked[i][j] = false;
            has_tile_spec[i][j] = false;
            minimap_mask[i][j] = 0;
        }
    }
    ClearTileObjects();
    ClearWarps();
    ClearSigns();
}

String MapController::GetName()
{
    return name;
}

int MapController::GetMapType()
{
    return map_type;
}

int MapController::GetMusicId()
{
    return music_id;
}

int MapController::GetMusicMode()
{
    return music_mode;
}

void MapController::ClearMusic()
{
    music_id = 0;
    music_mode = MusicMode_OnceOnChange;
}

int MapController::GetMapId()
{
    return loaded_map_id;
}

void MapController::SetCenterX(int x)
{
    center_x = x;
}

void MapController::SetCenterY(int y)
{
    center_y = y;
}

int MapController::GetHeight()
{
    return height;
}

int MapController::GetWidth()
{
    return width;
}

int MapController::GetCenterX()
{
    return center_x;
}

int MapController::GetCenterY()
{
    return center_y;
}

int MapController::GetScrollStep()
{
    return scroll_step;
}

int MapController::GetScrollDirection()
{
    return scroll_direction;
}

bool MapController::IsMinimapDisabled()
{
    return minimap_disabled;
}

bool MapController::IsWarpDelayed()
{
    bool delayed = false;
    if (warp_delay > 0)
        delayed = true;
    return delayed;
}

void MapController::DelayWarp()
{
    warp_delay = 10;
}

// Asks for the view to scroll one tile in the direction on the next step.
void MapController::StartScroll(int direction)
{
    scroll_requested = true;
    scroll_direction = direction;
    cursor_update_pending = true;
}

char MapController::IsScrolling()
{
    return scrolling || scroll_requested;
}

bool MapController::IsCursorUpdatePending()
{
    return cursor_update_pending;
}

void MapController::BlockActionsBriefly()
{
    action_blocked = true;
    action_block_tick = true;
}

void MapController::FreezePlayer()
{
    frozen = true;
}

void MapController::UnfreezePlayer()
{
    frozen = false;
}

// Whether the player is held: briefly blocked, frozen for a warp or waiting out a warp delay.
char MapController::IsActionBlocked()
{
    return action_blocked || frozen || warp_delay > 0;
}

bool MapController::HasPathMarker()
{
    return path_marker_shown;
}

void MapController::SetPathMarker(int x, int y)
{
    path_marker_x = x;
    path_marker_y = y;
    path_marker_timer = 7;
    path_marker_shown = true;
}

int MapController::GetPathMarkerX()
{
    return path_marker_x;
}

int MapController::GetPathMarkerY()
{
    return path_marker_y;
}

int MapController::GetPathMarkerTimer()
{
    return path_marker_timer;
}
