using System;
using System.Runtime.InteropServices;
using Nebula;
using Nebula.Game;
using Nebula.Ui;

[assembly: NebulaGamePlugin(typeof(RmlUiScriptTests.UiTestPlugin))]

namespace RmlUiScriptTests
{
    /// <summary>
    /// Builds a document from script through Nebula.Ui. The native self test (testrmlui -selftest)
    /// clicks through it and checks what the handlers did.
    /// </summary>
    public sealed class UiTestPlugin : IGamePlugin
    {
        [DllImport("__Internal", EntryPoint = "RmlUiTestPlayer")]
        private static extern ulong GetTestPlayer();

        private DataModel model;
        private Document document;
        private EventListener counter;
        private EventListener checker;
        private int clicks;

        public void OnLoad(GamePluginContext context)
        {
            context.SetApplication(new NebulaApp());

            // bind before loading the document that uses the model
            this.model = Ui.CreateDataModel("script");
            this.model.BindComponent("player", GetTestPlayer(), NebulaApiV1.GetComponentId("Tests.PlayerStats"));
            this.model.BindEvent("rename", e => this.document.GetElementById("scriptstatus").InnerRml = "event from " + e.Current.GetAttribute("id"));

            this.document = Ui.LoadDocument("proj:tests/testrmlui/data/script.rml");
            this.document.GetElementById("scripttitle").InnerRml = "Hello from C#";

            // counts two clicks, then stops listening
            this.counter = this.document.GetElementById("scriptbutton").AddEventListener("click", e =>
            {
                this.clicks++;
                this.document.GetElementById("scriptcount").InnerRml = this.clicks + " clicks";
                if (this.clicks == 2)
                {
                    this.counter.Dispose();
                }
            });

            // an element held across frames reads as invalid once it is gone
            Element temp = this.document.GetElementById("scripttemp");
            this.checker = this.document.GetElementById("scriptcheck").AddEventListener("click", e =>
                this.document.GetElementById("scriptvalid").InnerRml = temp.IsValid ? "alive" : "gone");

            this.document.Show();
        }

        public void OnUnload()
        {
            // at shutdown the UI has stopped already and took everything with it
            if (!Ui.IsActive)
            {
                return;
            }
            this.counter.Dispose();
            this.checker.Dispose();
            this.model.Remove();
            this.document.Close();
        }
    }
}
