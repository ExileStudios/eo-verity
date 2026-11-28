// What the VCL did when it streamed MainForm.dfm into TGUI (ADAPTATIONS.md A-FORM): the components in the .dfm's
// order, with its property values and event bindings. OnCreate (FormCreate) is fired by the caller afterwards, as
// the VCL did in AfterConstruction (OldCreateOrder = False).
#include "app/MainFormLoader.h"

#include "MainForm.h"

namespace verity::app {

void LoadMainForm(TGUI* gui)
{
    gui->Caption = "Endless Advanced Server";

    gui->panel_connections = new TPanel(gui);
    gui->panel_send = new TPanel(gui);
    gui->panel_send->Hint = "send";
    gui->panel_received = new TPanel(gui);
    gui->panel_received->Hint = "received";
    gui->panel_buffer = new TPanel(gui);
    gui->panel_buffer->Hint = "db buffer";

    gui->server = new TServerSocket(gui);
    gui->server->Active = false;
    gui->server->Port = 0;
    gui->server->ServerType = stNonBlocking;
    gui->server->OnClientConnect = [gui](TObject* sender, TCustomWinSocket* socket) {
        gui->serverClientConnect(sender, socket);
    };
    gui->server->OnClientDisconnect = [gui](TObject* sender, TCustomWinSocket* socket) {
        gui->serverClientDisconnect(sender, socket);
    };
    gui->server->OnClientRead = [gui](TObject* sender, TCustomWinSocket* socket) {
        gui->serverClientRead(sender, socket);
    };
    gui->server->OnClientError = [gui](TObject* sender, TCustomWinSocket* socket, TErrorEvent event, int& code) {
        gui->serverClientError(sender, socket, event, code);
    };

    gui->mysql = new TDatabase(gui);
    gui->mysql->AliasName = "endless_database";
    gui->mysql->DatabaseName = "endless_db";
    gui->mysql->LoginPrompt = false;
    gui->mysql->SessionName = "myses";

    gui->myquery = new TQuery(gui);
    gui->myquery->DatabaseName = "endless_db";
    gui->myquery->SessionName = "myses";

    gui->timer = new TTimer(gui);
    gui->timer->Enabled = false;
    gui->timer->Interval = 65;
    gui->timer->OnTimer = [gui](TObject* sender) { gui->timerTimer(sender); };

    gui->mysession = new TSession(gui);
    gui->mysession->SessionName = "myses";
    gui->mysession->SQLHourGlass = false;

    gui->ApplicationEvents1 = new TApplicationEvents(gui);
    gui->ApplicationEvents1->OnException = [gui](TObject* sender, Sysutils::Exception* e) {
        gui->ApplicationEvents1Exception(sender, e);
    };
}

} // namespace verity::app
