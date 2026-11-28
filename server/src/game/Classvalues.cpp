#include <vcl.h>
#pragma hdrstop

#include "Classvalues.h"
#include "Classvalue.h"
#include "Constants.h"

#pragma package(smart_init)

ClassValues::ClassValues()
{
    encode_scratch = new char[8];
    record_index = -1;
    loaded = false;
    file_id = 0;
    string_list = new TStringList();
    Load();
}

ClassValues::~ClassValues()
{
}

// Reads pub/dat001.ecf and the files after it until every class is loaded.
void ClassValues::Load()
{
    int file;
    int count;
    int total;
    int file_handle;
    if (!loaded)
    {
        file = 1;
        count = 0;
        total = 1;
        do
        {
            String data;
            String path = "./pub/dat";
            if (file < 10)
                path = path + "00" + IntToStr(file) + ".ecf";
            else
                path = path + "0" + IntToStr(file) + ".ecf";
            try
            {
                int file_size;
                char *buffer;
                file_handle = FileOpen(path.c_str(), fmOpenRead);
                file_size = FileSeek(file_handle, 0, 2);
                FileSeek(file_handle, 0, 0);
                buffer = new char[file_size + 1];
                FileRead(file_handle, buffer, file_size);
                if (file_size >= 0) buffer[file_size] = 0;
                FileClose(file_handle);
                data = buffer;
                data.SetLength(file_size);
                delete[] buffer;
                // a file without the ECF header ends the loading
                if (data[1] != 'E' || data[2] != 'C' || data[3] != 'F')
                    return;
                string_list->Add(data);
                // .. the first file's header holds the number of classes
                if (file == 1)
                {
                    rid[0] = DecodeNumber(data.SubString(4, 2));
                    rid[1] = DecodeNumber(data.SubString(6, 2));
                    int header_count = DecodeNumber(data.SubString(8, 2));
                    int version = DecodeNumber(data.SubString(10, 1));
                    total = header_count;
                    num_records = header_count;
                }
                data.Delete(1, 10);
                for (int i = 0; count < total && i < 250; i++)
                {
                    int name_length = DecodeNumber(data.SubString(1, 1));
                    AddClass(GetCount() + 1, DecodeNumber(data.SubString(name_length + 2, 1)), data.SubString(2, name_length),
                        DecodeNumber(data.SubString(name_length + 3, 1)), DecodeNumber(data.SubString(name_length + 4, 2)),
                        DecodeNumber(data.SubString(name_length + 6, 2)), DecodeNumber(data.SubString(name_length + 8, 2)),
                        DecodeNumber(data.SubString(name_length + 10, 2)), DecodeNumber(data.SubString(name_length + 12, 2)),
                        DecodeNumber(data.SubString(name_length + 14, 2)));
                    count++;
                    data.Delete(1, name_length + 15);
                }
            }
            catch (...)
            {
                FileClose(file_handle);
                loaded = false;
            }
            file++;
        } while (count < total);
        file_id = file - 1;
        loaded = true;
    }
    return;
}

void ClassValues::AddClass(int id, int parent_type, String name, short stat_group, short str, short intl, short wis,
    short agi, short con, short cha)
{
    ClassValue record(id);
    record.name = name;
    record.parent_type = parent_type;
    record.stat_group = stat_group;
    record.str = str;
    record.intl = intl;
    record.wis = wis;
    record.agi = agi;
    record.con = con;
    record.cha = cha;
    record_list.insert(record_list.end(), record);
}

ClassValue &Classvalues_Slot(vector<ClassValue> &list, int index)
{
    return list[index];
}

// True when the class is the required one, or comes from it through its parents; 0 requires nothing.
char ClassValues::ClassMatches(int class_id, int class_requirement)
{
    if (!class_requirement)
        return true;
    while (class_id > 0)
    {
        if (class_id == class_requirement)
            return true;
        class_id = record_list[class_id - 1].parent_type;
    }
    return false;
}

// The class at index; one out of range gives the first class.
ClassValue ClassValues::GetByIndex(int index)
{
    if (index < 0 || record_list.size() - 1 < (unsigned int)index)
        index = 0;
    return record_list[index];
}

int ClassValues::GetCount()
{
    return record_list.size();
}

// Reads a number of up to four bytes; a 254 or a 0 ends it.
DEFINE_DECODE_NUMBER(ClassValues)
