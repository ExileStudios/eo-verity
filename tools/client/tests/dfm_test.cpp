// verity-clientdev dfm2cpp: the form's creation code from a text .dfm.
#include "Dfm.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using namespace verity::clientdev::dfm;

const std::string kForm = R"(object MainForm: TMainForm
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
    const std::string code = GenerateOf(kForm);
    const std::size_t first = code.find("form.Caps1 = form.InsertComponent(std::make_unique<TDDSCaps>(&form));");
    const std::size_t second = code.find("form.Desc1 = form.InsertComponent(std::make_unique<TDDSurfaceDesc>(&form));");
    ASSERT_NE(first, std::string::npos);
    ASSERT_NE(second, std::string::npos);
    EXPECT_LT(first, second);
}

TEST(ClientDevDfm, PropertiesSetsReferencesAndFlags)
{
    const std::string code = GenerateOf(kForm);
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
    const std::string code = GenerateOf(kForm);
    EXPECT_FALSE(Has(code, "Left"));
    EXPECT_FALSE(Has(code, "OldCreateOrder"));
}

TEST(ClientDevDfm, EventsBindToFormMethodsAndOnCreateRunsLast)
{
    const std::string code = GenerateOf(kForm);
    EXPECT_TRUE(Has(code, "form.OnCreate = Handler(form, &TMainForm::FormCreate);"));
    EXPECT_TRUE(Has(code, "form.client->OnRead = Handler(form, &TMainForm::clientRead);"));
    EXPECT_LT(code.find("*reference = &form;"), code.find("InsertComponent"));
    EXPECT_LT(code.find("Handler(form, &TMainForm::clientRead)"), code.find("application.FormLoaded(&form);"));
}

TEST(ClientDevDfm, UnknownPropertyStopsTheBuild)
{
    try {
        GenerateOf(Replaced(kForm, "  Port = 8078\n", "  Port = 8078\n  Service = 'x'\n"));
        FAIL() << "an unknown property was emitted";
    } catch (const DfmError& error) {
        EXPECT_TRUE(Has(error.what(), "client.Service")) << error.what();
    }
}

TEST(ClientDevDfm, ReferenceToMissingComponentStopsTheBuild)
{
    EXPECT_THROW(GenerateOf(Replaced(kForm, "SCaps = Caps1", "SCaps = Nowhere")), DfmError);
}

TEST(ClientDevDfm, UnbalancedDfmIsAnError)
{
    EXPECT_THROW(Parse(kForm.substr(0, kForm.rfind("end"))), DfmError);
}

} // namespace
