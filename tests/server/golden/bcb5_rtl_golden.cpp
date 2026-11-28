// Reference values from the real C++Builder 5 RTM runtime, for the compat/core tests.
//
// Build with BCB5 RTM's command-line compiler (not part of the normal build; nothing of Borland's is copied into
// the repository, only the values this program prints):
//   bcc32 -tW -tWM -O- -v- bcb5_rtl_golden.cpp vcl50.lib
// then run it: it writes bcb5_rtl.txt next to itself. The tests read that file.
#include <vcl.h>
#pragma hdrstop
#include <stdio.h>
#include <stdlib.h>

static void line(const char* key, const String& value)
{
    printf("%s=", key);
    for (int i = 1; i <= value.Length(); i++)
    {
        unsigned char c = (unsigned char)value[i];
        if (c < 32 || c >= 127 || c == '%' || c == '|')
            printf("%%%02X", c);
        else
            printf("%c", c);
    }
    printf("|\n");
    fflush(stdout);
}

static void num(const char* key, double v)
{
    printf("%s=%.17g|\n", key, v);
    fflush(stdout);
}

static String tryStrToInt(const String& s)
{
    try
    {
        return IntToStr(StrToInt(s));
    }
    catch (Exception& e)
    {
        return "EConvertError:" + e.Message;
    }
    catch (...)
    {
        return "exception";
    }
}

static String tryIndex(const String& s, int i)
{
    try
    {
        return String(s[i]);
    }
    catch (Exception& e)
    {
        return "Exception:" + e.Message;
    }
    catch (...)
    {
        return "exception";
    }
}

WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    freopen("bcb5_rtl.txt", "w", stdout);
    char key[64];
    // --- random: the main thread's state at start, then seeded runs ---
    for (int i = 0; i < 8; i++)
    {
        sprintf(key, "random_start_%d", i);
        line(key, IntToStr(random(1000)));
    }
    srand(12345);
    for (int i = 0; i < 8; i++)
    {
        sprintf(key, "rand_12345_%d", i);
        line(key, IntToStr(rand()));
    }
    srand(777);
    for (int i = 0; i < 8; i++)
    {
        sprintf(key, "lrand_777_%d", i);
        line(key, IntToStr((int)_lrand()));
    }
    srand(42);
    for (int i = 0; i < 16; i++)
    {
        sprintf(key, "random100_42_%d", i);
        line(key, IntToStr(random(100)));
    }
    srand(42);
    line("random0_42", IntToStr(random(0)));
    line("random7_after_random0", IntToStr(random(7)));

    // --- IntToStr / IntToHex ---
    int minus_one = -1;
    line("inttostr_dword_minus1", IntToStr((DWORD)minus_one));
    line("inttostr_int_minus1", IntToStr(minus_one));
    line("inttohex_255_2", IntToHex(255, 2));
    line("inttohex_minus1_3", IntToHex(-1, 3));
    line("inttohex_10_4", IntToHex(10, 4));
    line("inttohex_big_2", IntToHex(4160 * 1234, 2));
    DWORD volserial = 3000000000u;
    String vs = volserial;
    line("string_from_dword", vs);

    // --- StrToInt ---
    const char* ints[] = {"12", " 12", "12 ", "+5", "-5", "-", "", "0", "00", "007", "0x10", "$ff", "X1F", "-$10",
        "2147483647", "2147483648", "-2147483648", "-2147483649", "4294967295", "$FFFFFFFF", "$100000000", "1e3",
        "  -0", "0 ", "12a", 0};
    for (int i = 0; ints[i]; i++)
    {
        sprintf(key, "strtoint_%d", i);
        line(key, String(ints[i]) + "->" + tryStrToInt(ints[i]));
    }
    line("strtointdef_bad", IntToStr(StrToIntDef("x", 99)));

    // --- AnsiString ---
    String s = "abcdef";
    line("sub_0_2", s.SubString(0, 2));
    line("sub_1_2", s.SubString(1, 2));
    line("sub_3_100", s.SubString(3, 100));
    line("sub_6_1", s.SubString(6, 1));
    line("sub_7_1", s.SubString(7, 1));
    line("sub_2_minus1", s.SubString(2, -1));
    line("sub_2_0", s.SubString(2, 0));
    String d;
    d = s; d.Delete(0, 1); line("del_0_1", d);
    d = s; d.Delete(3, 2); line("del_3_2", d);
    d = s; d.Delete(6, 10); line("del_6_10", d);
    d = s; d.Delete(7, 1); line("del_7_1", d);
    d = s; d.Delete(2, 0); line("del_2_0", d);
    d = s; d.Delete(2, -3); line("del_2_minus3", d);
    d = s; d.Insert("X", 0); line("ins_0", d);
    d = s; d.Insert("X", -5); line("ins_minus5", d);
    d = s; d.Insert("X", 3); line("ins_3", d);
    d = s; d.Insert("X", 7); line("ins_7", d);
    d = s; d.Insert("X", 100); line("ins_100", d);
    d = s; d.Insert("", 2); line("ins_empty", d);
    d = s; d.Insert(d, 3); line("ins_self", d);
    line("pos_cd", IntToStr(s.Pos("cd")));
    line("pos_empty", IntToStr(s.Pos("")));
    line("pos_missing", IntToStr(s.Pos("x")));
    line("pos_in_empty", IntToStr(String("").Pos("a")));
    line("char_ctor_A_len", IntToStr(String('A').Length()));
    line("char_ctor_nul_len", IntToStr(String((char)0).Length()));
    line("index_0", tryIndex(s, 0));
    line("index_7", tryIndex(s, 7));
    line("index_6", tryIndex(s, 6));
    line("index_empty_1", tryIndex("", 1));
    line("plus_char", s + 'g');
    line("plus_int", s + 5);
    line("cstr_plus", "x" + s);
    line("double_1_5", String(1.5));
    line("double_1e20", String(1e20));
    line("double_0_1", String(0.1));
    line("double_neg", String(-2.25e-7));
    line("double_third", String(1.0 / 3.0));
    d = s; d.SetLength(3); line("setlength_3", d);
    d = s; d.SetLength(0); line("setlength_0", d);
    d = s; d.SetLength(-2); line("setlength_minus2", d);
    char hi[] = {(char)0xC0, (char)0xC9, (char)0xD7, (char)0xDE, (char)0xDF, (char)0x8A, (char)0x9F, 'Q', 0};
    line("lowercase_sysutils", LowerCase(hi));
    line("lowercase_ansi", AnsiLowerCase(hi));
    line("lowercase_member", String(hi).LowerCase());
    char lo[] = {(char)0xE0, (char)0xE9, (char)0xF7, (char)0xFE, (char)0xFF, (char)0x9A, (char)0xDF, 'q', 0};
    line("uppercase_sysutils", UpperCase(lo));
    line("uppercase_ansi", AnsiUpperCase(lo));
    line("trim", Trim(String("  a b \t\r\n")));
    line("cmp_lt_high", IntToStr(String("a") < String(hi)));
    line("cmp_eq", IntToStr(String("abc") == "abc"));

    // --- dates ---
    TDateTime dt = EncodeDate(2026, 11, 24) + EncodeTime(13, 5, 7, 89);
    num("datetime_value", (double)dt);
    TTimeStamp ts = DateTimeToTimeStamp(dt);
    line("ts_time", IntToStr(ts.Time));
    line("ts_date", IntToStr(ts.Date));
    TDateTime midnight = EncodeDate(2026, 1, 1);
    ts = DateTimeToTimeStamp(midnight);
    line("ts_midnight_time", IntToStr(ts.Time));
    line("ts_midnight_date", IntToStr(ts.Date));
    TDateTime old = EncodeDate(1850, 6, 15) + EncodeTime(6, 0, 0, 0);
    ts = DateTimeToTimeStamp(old);
    line("ts_old_time", IntToStr(ts.Time));
    line("ts_old_date", IntToStr(ts.Date));
    line("datetostr_default", DateToStr(dt));
    line("timetostr_default", TimeToStr(dt));
    line("timetostr_am", TimeToStr(EncodeTime(0, 4, 5, 0)));
    line("timetostr_noon", TimeToStr(EncodeTime(12, 0, 0, 0)));
    line("datestring_default", dt.DateString());
    DateSeparator = 47;
    ShortDateFormat = "yyyy/mm/dd";
    line("datetostr_server", DateToStr(dt));
    line("datestring_server", dt.DateString());
    line("formatdatetime_mix", FormatDateTime("d-m-yy h:nn:ss hh mm", dt));

    // --- EncodeNumber's long double quotient: (unsigned)(double)(v * 1/253 as long double) vs v / 253 ---
    {
        int mismatches = 0;
        unsigned first_bad = 0;
        for (unsigned v = 0; v < 64009u * 253u; v++)
        {
            double scaled = v * 0.00395256916996047430813L;
            unsigned q = scaled;
            if (q != v / 253)
            {
                if (!mismatches)
                    first_bad = v;
                mismatches++;
            }
        }
        line("encode_quotient_mismatches_to_16194277", IntToStr(mismatches));
        line("encode_quotient_first_bad", IntToStr((__int64)first_bad));
    }
    {
        unsigned samples[] = {253u, 506u, 64009u, 16194277u, 4097152009u, 4294967295u, 2147483647u, 1000000000u,
            253u * 253u * 253u * 253u - 1u, 0};
        for (int i = 0; samples[i]; i++)
        {
            double scaled = samples[i] * 0.00395256916996047430813L;
            unsigned q = scaled;
            sprintf(key, "encode_quotient_%u", samples[i]);
            line(key, IntToStr((__int64)q));
        }
    }

    // --- TStringList ---
    TStringList* list = new TStringList();
    list->Add("banana");
    list->Add("Apple");
    list->Add("apple");
    list->Add("co-op");
    list->Add("coop");
    list->Add("_under");
    list->Add("10");
    list->Add("9");
    list->Add("Zed");
    list->Add("ecole");
    list->Add(String((char)0xE9) + "cole");
    list->Add("[x]");
    list->Add("~tilde");
    list->Add("a b");
    list->Add("ab");
    list->Sort();
    String joined = "";
    for (int i = 0; i < list->Count; i++)
        joined = joined + list->Strings[i] + ",";
    line("sort_order", joined);
    list->Clear();
    list->Text = "one\r\ntwo\nthree\rfour\r\n\r\nsix";
    line("text_count", IntToStr(list->Count));
    line("text_roundtrip", list->Text);
    line("indexof_TWO", IntToStr(list->IndexOf("TWO")));
    delete list;
    return 0;
}
