#ifndef Ctrl_inventoryH
#define Ctrl_inventoryH

#include <new>
#include <vector.h>

struct Tooltip;

#include "Iteminventory.h"

#define DRAG_DELAY_IDLE 1000
#define INVENTORY_CELL_SIZE 26
#define ITEM_SIZE_MAX_NARROW 3

// The inventory grid: the items and their cells, dragging between cells and from the paperdoll, the drop and junk
// buttons, and the layout saved in the registry.
struct InventoryController
{
    bool left_button_hovered;
    bool right_button_hovered;
    vector<InventoryItem> items;
    vector<InventoryItem> layout_backup;
    vector<InventoryItem> trial_backup;
    vector<InventoryItem> loaded_items;
    vector<InventoryItem> saved_slots;
    Tooltip *tooltip;
    int hover_item_size;
    int hover_item_id;
    int hover_col;
    int hover_row;
    int hover_col_end;
    int hover_row_end;
    char has_hover;
    bool drop_blocked;
    int hover_text_width;
    int pending_use_item_id;
    int drag_x;
    int drag_y;
    int drag_graphic;
    int drag_item_size;
    int drag_item_id;
    char is_dragging;
    bool dragging_from_paperdoll;
    int paperdoll_slot_graphic;
    int paperdoll_sub_slot;
    char drag_started;
    int last_mouse_x;
    int last_mouse_y;
    int drag_delay_ticks;
    int mouse_x;
    int mouse_y;
    bool input_enabled;
    bool equip_pending;
    bool hotswap_supported;
    char unused_bytes[21];
    bool hover_dirty;
    bool items_dirty;
    char drag_dirty;
    char second_unused_bytes[5];
    int click_ticks;
    int click_col;
    int click_row;
    int hover_message_delay;
    int change_item_ids[20];
    int change_cols[20];
    int change_rows[20];
    int change_count;
    bool changes_overflowed;

    InventoryController();
    ~InventoryController();
    void Tick();
    void SuppressHoverMessage();
    void Clear();
    char TestAddItem(int item_id);
    char CanFitTradeItems();
    bool TestAndClearHoverDirty();
    bool TestAndClearItemsDirty();
    bool TestAndClearDragDirty();
    void MarkHoverDirty();
    void MarkItemsDirty();
    void MarkDragDirty();
    int UseItem(int item_id, int category);
    int FinishUse(int outcome);
    int RefuseUse(int outcome, int sound);
    void PlayUseSound(int item_type);
    void MouseMove(int x, int y);
    void RefreshHover();
    void UpdateItemHover(int x, int y);
    void MouseDown(int x, int y, int button);
    InventoryItem * ItemAt(int col, int row);
    void CancelDrag();
    void BackupLayout();
    void RestoreLayoutBackup();
    void RevertDragLayout();
    void MouseUp();
    void UpdateButtonHover(int x, int y);
    void ResetLayoutChanges();
    void RecordLayoutChange(int item_id, int col, int row);
    void SaveLayout();
    void SaveLayoutChanges();
    char HasItem(int item_id);
    char HasKey(int key_id);
    bool HasRoomForItem(int item_id);
    bool AddItemQuietly(int item_id, int amount);
    bool AddItem(int item_id, int amount, char set_amount);
    char RemoveItem(int item_id, int amount);
    int GetTotalWeight();
    void SetItemAmount(int item_id, int amount);
    int GetItemAmount(int item_id);
    void AddLoadedItem(int item_id, int amount);
    bool IsInSavedSlots(int item_id);
    void PlaceLoadedItems();
    void PlaceRemainingItems();
};

#endif
