// verity-clientdev dfm2cpp: the form's creation code from a text and a binary .dfm.
#include "Dfm.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using namespace verity::clientdev::dfm;

const std::string& FormText()
{
    static const std::string text = R"(object MainForm: TMainForm
  Left = 386
  BorderStyle = bsNone
  Caption = 'Endless Online'
  ClientHeight = 488
  Font.Style = []
  OldCreateOrder = True
  OnCreate = FormCreate
  object Caps1: TDDSCaps
    Caps_ = [ddscaps_primarysurface, ddscaps_videomemory]
    Left = 38
  end
  object Desc1: TDDSurfaceDesc
    Flags_ = [ddsd_caps]
    SCaps = Caps1
  end
  object Buffer1: TDSBufferDesc
    Flags_ = [dsbcaps_getcurrentposition2_]
  end
  object client: TClientSocket
    Active = False
    Port = 8078
    OnRead = clientRead
  end
end
)";
    return text;
}

std::string GenerateOf(const std::string& text)
{
    return Generate(Parse(text), "TMainForm.h");
}

std::string Replaced(std::string text, const std::string& from, const std::string& to)
{
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    return at == std::string::npos ? text : text.replace(at, from.size(), to);
}

bool Has(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

TEST(ClientDevDfm, ComponentsAreCreatedInOrderAndOwnedByTheForm)
{
    const std::string code = GenerateOf(FormText());
    const std::size_t first = code.find("form.Caps1 = form.InsertComponent(std::make_unique<TDDSCaps>(&form));");
    const std::size_t second = code.find("form.Desc1 = form.InsertComponent(std::make_unique<TDDSurfaceDesc>(&form));");
    ASSERT_NE(first, std::string::npos);
    ASSERT_NE(second, std::string::npos);
    EXPECT_LT(first, second);
}

TEST(ClientDevDfm, PropertiesSetsReferencesAndFlags)
{
    const std::string code = GenerateOf(FormText());
    EXPECT_TRUE(Has(code, "form.BorderStyle = bsNone;"));
    EXPECT_TRUE(Has(code, "form.Caption = \"Endless Online\";"));
    EXPECT_TRUE(Has(code, "form.ClientHeight = 488;"));
    EXPECT_TRUE(Has(code, "form.Font->Style = TFontStyles();"));
    EXPECT_TRUE(Has(code, "form.Caps1->Caps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_VIDEOMEMORY;"));
    EXPECT_TRUE(Has(code, "form.Desc1->SCaps = form.Caps1;"));
    // A trailing underscore only marked a clashing set element name.
    EXPECT_TRUE(Has(code, "form.Buffer1->Flags = DSBCAPS_GETCURRENTPOSITION2;"));
    EXPECT_TRUE(Has(code, "form.client->Active = false;"));
    EXPECT_TRUE(Has(code, "form.client->Port = 8078;"));
}

TEST(ClientDevDfm, DesignOnlyPropertiesAreNotEmitted)
{
    const std::string code = GenerateOf(FormText());
    EXPECT_FALSE(Has(code, "Left"));
    EXPECT_FALSE(Has(code, "OldCreateOrder"));
}

TEST(ClientDevDfm, EventsBindToFormMethodsAndOnCreateRunsLast)
{
    const std::string code = GenerateOf(FormText());
    EXPECT_TRUE(Has(code, "form.OnCreate = Handler(form, &TMainForm::FormCreate);"));
    EXPECT_TRUE(Has(code, "form.client->OnRead = Handler(form, &TMainForm::clientRead);"));
    EXPECT_LT(code.find("*reference = &form;"), code.find("InsertComponent"));
    EXPECT_LT(code.find("Handler(form, &TMainForm::clientRead)"), code.find("application.FormLoaded(&form);"));
}

TEST(ClientDevDfm, UnknownPropertyStopsTheBuild)
{
    try {
        GenerateOf(Replaced(FormText(), "  Port = 8078\n", "  Port = 8078\n  Service = 'x'\n"));
        FAIL() << "an unknown property was emitted";
    } catch (const DfmError& error) {
        EXPECT_TRUE(Has(error.what(), "client.Service")) << error.what();
    }
}

TEST(ClientDevDfm, ReferenceToMissingComponentStopsTheBuild)
{
    EXPECT_THROW(GenerateOf(Replaced(FormText(), "SCaps = Caps1", "SCaps = Nowhere")), DfmError);
}

TEST(ClientDevDfm, UnbalancedDfmIsAnError)
{
    EXPECT_THROW(Parse(FormText().substr(0, FormText().rfind("end"))), DfmError);
}

std::string Short(const std::string& text)
{
    return std::string(1, static_cast<char>(text.size())) + text;
}

std::string Little(unsigned value, std::size_t size)
{
    std::string out;
    for (std::size_t i = 0; i < size; ++i) {
        out += static_cast<char>((value >> (8 * i)) & 0xFFU);
    }
    return out;
}

std::string Prop(const std::string& name, ValueType kind, const std::string& payload = {})
{
    return Short(name) + static_cast<char>(kind) + payload;
}

std::string Obj(const std::string& className, const std::string& name, const std::vector<std::string>& props,
                const std::string& children = {})
{
    std::string out = Short(className) + Short(name);
    for (const std::string& prop : props) {
        out += prop;
    }
    return out + std::string(1, '\0') + children + std::string(1, '\0');
}

std::string Set(const std::vector<std::string>& names)
{
    std::string out;
    for (const std::string& name : names) {
        out += Short(name);
    }
    return out + std::string(1, '\0');
}

// FormText() as the IDE saves it in binary (TPF0), behind the 16-bit resource header a .dfm file carries.
std::string BinaryForm()
{
    const std::string caps = Obj("TDDSCaps", "Caps1",
                                 {Prop("Caps_", kSet, Set({"ddscaps_primarysurface", "ddscaps_videomemory"})),
                                  Prop("Left", kInt8, Little(38, 1))});
    const std::string desc = Obj("TDDSurfaceDesc", "Desc1",
                                 {Prop("Flags_", kSet, Set({"ddsd_caps"})), Prop("SCaps", kIdent, Short("Caps1"))});
    const std::string buffer =
        Obj("TDSBufferDesc", "Buffer1", {Prop("Flags_", kSet, Set({"dsbcaps_getcurrentposition2_"}))});
    const std::string client = Obj(
        "TClientSocket", "client",
        {Prop("Active", kFalse), Prop("Port", kInt16, Little(8078, 2)), Prop("OnRead", kIdent, Short("clientRead"))});
    const std::string form =
        Obj("TMainForm", "MainForm",
            {Prop("Left", kInt16, Little(386, 2)), Prop("BorderStyle", kIdent, Short("bsNone")),
             Prop("Caption", kString, Short("Endless Online")), Prop("ClientHeight", kInt16, Little(488, 2)),
             Prop("Font.Style", kSet, std::string(1, '\0')), Prop("OldCreateOrder", kTrue),
             Prop("OnCreate", kIdent, Short("FormCreate"))},
            caps + desc + buffer + client);
    const std::string body = "TPF0" + form;
    return std::string("\xff\x0a\x00", 3) + std::string("TMAINFORM\0", 10) + "\x30\x10" +
           Little(static_cast<unsigned>(body.size()), 4) + body;
}

TEST(ClientDevBinaryDfm, ABinaryDfmReadsAsItsText)
{
    ASSERT_TRUE(IsBinary(BinaryForm()));
    const std::string text = BinaryToText(BinaryForm());
    EXPECT_TRUE(Has(text, "object MainForm: TMainForm"));
    EXPECT_TRUE(Has(text, "  Caption = 'Endless Online'"));
    EXPECT_TRUE(Has(text, "    Caps_ = [ddscaps_primarysurface, ddscaps_videomemory]"));
    EXPECT_EQ(GenerateOf(text), GenerateOf(FormText()));
}

TEST(ClientDevBinaryDfm, StringsAreQuotedAsTheTextDfmWritesThem)
{
    EXPECT_EQ(TextString("it's"), "'it''s'");
    EXPECT_EQ(TextString("a\tb"), "'a'#9'b'");
    EXPECT_EQ(TextString(""), "''");
}

TEST(ClientDevBinaryDfm, AnUnknownValueTypeStopsTheBuild)
{
    const std::string data = Replaced(BinaryForm(), std::string(1, static_cast<char>(kInt16)) + Little(8078, 2),
                                      std::string(1, static_cast<char>(kExtended)) + std::string(10, '\0'));
    EXPECT_THROW(BinaryToText(data), DfmError);
}

TEST(ClientDevBinaryDfm, AnLStringReadsItsOwnBytes)
{
    const std::string data = Replaced(BinaryForm(), Prop("Caption", kString, Short("Endless Online")),
                                      Prop("Caption", kLString, Little(14, 4) + "Endless Online"));
    EXPECT_TRUE(Has(BinaryToText(data), "  Caption = 'Endless Online'"));
}

TEST(ClientDevBinaryDfm, ATruncatedFileIsAnError)
{
    const std::string data = BinaryForm();
    EXPECT_THROW(BinaryToText(data.substr(0, data.size() - 3)), DfmError);
}

} // namespace
