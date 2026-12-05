#include <vcl.h>
#pragma hdrstop

#include "Quest.h"

#pragma package(smart_init)

Quest::Quest(int quest_id)
{
    this->quest_id = quest_id;
    this->state_count = 0;
    this->loaded = false;
    this->version = 0; // A-UNINIT-9: the zeroed heap's 0, until the file's version line sets it
}

Quest::~Quest()
{
}
