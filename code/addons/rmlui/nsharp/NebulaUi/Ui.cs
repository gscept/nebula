using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

/*
    Nebula.Ui, scripting access to the RmlUi addon.

    Documents and elements are handles into the native side. An element RmlUi has destroyed reads as
    invalid (IsValid is false), so a script can keep element references across frames. Check IsValid
    before using one that may be gone, every other call asserts on a destroyed element.

    Event handlers run on the main thread, inside RmlUi's input or update processing. An exception in a
    handler is reported and doesn't reach the engine.

    A plugin should dispose its listeners and remove its data models in OnUnload, so nothing calls into an
    unloaded assembly after a hot reload. At shutdown the UI stops before plugins unload, check Ui.IsActive.
 */

namespace Nebula
{
    namespace Ui
    {
        internal static unsafe class Native
        {
            /// <summary>
            /// __Internal is the executable, which exports the native side. NebulaEngine resolves it for itself
            /// and for the game plugin, this assembly has to do it for itself
            /// </summary>
            [ModuleInitializer]
            internal static void RegisterImportResolver()
            {
                try
                {
                    NativeLibrary.SetDllImportResolver(typeof(Native).Assembly, (string name, Assembly assembly, DllImportSearchPath? path) =>
                        name == "__Internal" ? NativeLibrary.GetMainProgramHandle() : IntPtr.Zero);
                }
                catch (InvalidOperationException)
                {
                    // already set, by a runtime that sets up every assembly it loads
                }
            }

            [DllImport("__Internal", EntryPoint = "RmlUiLoadFontFace")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool LoadFontFace([MarshalAs(UnmanagedType.LPUTF8Str)] string path, [MarshalAs(UnmanagedType.I1)] bool fallback);

            [DllImport("__Internal", EntryPoint = "RmlUiLoadDocument")]
            public static extern ulong LoadDocument([MarshalAs(UnmanagedType.LPUTF8Str)] string path);

            [DllImport("__Internal", EntryPoint = "RmlUiDocumentShow")]
            public static extern void DocumentShow(ulong document);

            [DllImport("__Internal", EntryPoint = "RmlUiDocumentHide")]
            public static extern void DocumentHide(ulong document);

            [DllImport("__Internal", EntryPoint = "RmlUiDocumentClose")]
            public static extern void DocumentClose(ulong document);

            [DllImport("__Internal", EntryPoint = "RmlUiIsActive")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool IsActive();

            [DllImport("__Internal", EntryPoint = "RmlUiSetImage")]
            public static extern void SetImage([MarshalAs(UnmanagedType.LPUTF8Str)] string name, int width, int height, byte* rgba);

            [DllImport("__Internal", EntryPoint = "RmlUiSetDebuggerVisible")]
            public static extern void SetDebuggerVisible([MarshalAs(UnmanagedType.I1)] bool visible);

            [DllImport("__Internal", EntryPoint = "RmlUiElementIsValid")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool ElementIsValid(ulong element);

            [DllImport("__Internal", EntryPoint = "RmlUiElementGetElementById")]
            public static extern ulong ElementGetElementById(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string id);

            [DllImport("__Internal", EntryPoint = "RmlUiElementGetDocument")]
            public static extern ulong ElementGetDocument(ulong element);

            [DllImport("__Internal", EntryPoint = "RmlUiElementGetInnerRml")]
            public static extern int ElementGetInnerRml(ulong element, byte* buffer, int bufferSize);

            [DllImport("__Internal", EntryPoint = "RmlUiElementSetInnerRml")]
            public static extern void ElementSetInnerRml(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string rml);

            [DllImport("__Internal", EntryPoint = "RmlUiElementGetAttribute")]
            public static extern int ElementGetAttribute(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string name, byte* buffer, int bufferSize);

            [DllImport("__Internal", EntryPoint = "RmlUiElementSetAttribute")]
            public static extern void ElementSetAttribute(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string name, [MarshalAs(UnmanagedType.LPUTF8Str)] string value);

            [DllImport("__Internal", EntryPoint = "RmlUiElementRemoveAttribute")]
            public static extern void ElementRemoveAttribute(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string name);

            [DllImport("__Internal", EntryPoint = "RmlUiElementSetClass")]
            public static extern void ElementSetClass(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string name, [MarshalAs(UnmanagedType.I1)] bool active);

            [DllImport("__Internal", EntryPoint = "RmlUiElementIsClassSet")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool ElementIsClassSet(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string name);

            [DllImport("__Internal", EntryPoint = "RmlUiElementSetProperty")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool ElementSetProperty(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string name, [MarshalAs(UnmanagedType.LPUTF8Str)] string value);

            [DllImport("__Internal", EntryPoint = "RmlUiElementRemoveProperty")]
            public static extern void ElementRemoveProperty(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string name);

            [DllImport("__Internal", EntryPoint = "RmlUiElementGetValue")]
            public static extern int ElementGetValue(ulong element, byte* buffer, int bufferSize);

            [DllImport("__Internal", EntryPoint = "RmlUiElementSetValue")]
            public static extern void ElementSetValue(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string value);

            [DllImport("__Internal", EntryPoint = "RmlUiElementFocus")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool ElementFocus(ulong element);

            [DllImport("__Internal", EntryPoint = "RmlUiElementAddEventListener")]
            public static extern ulong ElementAddEventListener(ulong element, [MarshalAs(UnmanagedType.LPUTF8Str)] string eventName, IntPtr callback, IntPtr release, IntPtr userData);

            [DllImport("__Internal", EntryPoint = "RmlUiRemoveEventListener")]
            public static extern void RemoveEventListener(ulong listener);

            [DllImport("__Internal", EntryPoint = "RmlUiCreateDataModel")]
            public static extern void CreateDataModel([MarshalAs(UnmanagedType.LPUTF8Str)] string model);

            [DllImport("__Internal", EntryPoint = "RmlUiRemoveDataModel")]
            public static extern void RemoveDataModel([MarshalAs(UnmanagedType.LPUTF8Str)] string model);

            [DllImport("__Internal", EntryPoint = "RmlUiBindComponent")]
            public static extern void BindComponent([MarshalAs(UnmanagedType.LPUTF8Str)] string model, [MarshalAs(UnmanagedType.LPUTF8Str)] string name, ulong entity, uint component);

            [DllImport("__Internal", EntryPoint = "RmlUiBindDataEvent")]
            public static extern void BindDataEvent([MarshalAs(UnmanagedType.LPUTF8Str)] string model, [MarshalAs(UnmanagedType.LPUTF8Str)] string name, IntPtr callback, IntPtr userData);

            [DllImport("__Internal", EntryPoint = "RmlUiDirtyVariable")]
            public static extern void DirtyVariable([MarshalAs(UnmanagedType.LPUTF8Str)] string model, [MarshalAs(UnmanagedType.LPUTF8Str)] string name);

            /// <summary>
            /// Reads a string through a native function that fills a buffer and returns the length it needs
            /// </summary>
            public delegate int StringReader(byte* buffer, int bufferSize);

            public static string ReadString(StringReader reader)
            {
                Span<byte> small = stackalloc byte[256];
                fixed (byte* ptr = small)
                {
                    int length = reader(ptr, small.Length);
                    if (length < small.Length)
                    {
                        return Encoding.UTF8.GetString(ptr, length);
                    }
                }
                byte[] large = new byte[reader(null, 0) + 1];
                fixed (byte* ptr = large)
                {
                    int length = reader(ptr, large.Length);
                    return Encoding.UTF8.GetString(ptr, Math.Min(length, large.Length - 1));
                }
            }

            // Callbacks from native code. The user value is a GCHandle to the managed handler

            [UnmanagedCallersOnly]
            public static void OnEvent(IntPtr userData, ulong current, ulong target)
            {
                try
                {
                    var handler = (Action<UiEvent>)GCHandle.FromIntPtr(userData).Target;
                    handler.Invoke(new UiEvent(Element.FromHandle(current), Element.FromHandle(target)));
                }
                catch (Exception exception)
                {
                    FaultReporter.Report("Ui event handler", exception);
                }
            }

            [UnmanagedCallersOnly]
            public static void OnRelease(IntPtr userData)
            {
                GCHandle.FromIntPtr(userData).Free();
            }

            public static readonly IntPtr EventCallback = (IntPtr)(delegate* unmanaged<IntPtr, ulong, ulong, void>)&OnEvent;
            public static readonly IntPtr ReleaseCallback = (IntPtr)(delegate* unmanaged<IntPtr, void>)&OnRelease;
        }

        /// <summary>
        /// An event as a handler sees it
        /// </summary>
        public readonly struct UiEvent
        {
            /// <summary>The element the listener is on</summary>
            public Element Current { get; }
            /// <summary>The element the event started at</summary>
            public Element Target { get; }

            public UiEvent(Element current, Element target)
            {
                this.Current = current;
                this.Target = target;
            }
        }

        /// <summary>
        /// An RmlUi element. Holding one after RmlUi destroys it is safe, it stops being valid
        /// </summary>
        public class Element : IEquatable<Element>
        {
            protected readonly ulong handle;

            internal Element(ulong handle)
            {
                this.handle = handle;
            }

            internal static Element FromHandle(ulong handle)
            {
                return handle != 0 ? new Element(handle) : null;
            }

            public ulong Handle => this.handle;

            /// <summary>Whether the element still exists</summary>
            public bool IsValid => Native.ElementIsValid(this.handle);

            /// <summary>The document the element is in</summary>
            public Document Document
            {
                get
                {
                    ulong document = Native.ElementGetDocument(this.handle);
                    return document != 0 ? new Document(document) : null;
                }
            }

            /// <summary>Find an element by id in this element's subtree</summary>
            public Element GetElementById(string id)
            {
                return FromHandle(Native.ElementGetElementById(this.handle, id));
            }

            /// <summary>The element's content as RML</summary>
            public unsafe string InnerRml
            {
                get => Native.ReadString((buffer, size) => Native.ElementGetInnerRml(this.handle, buffer, size));
                set => Native.ElementSetInnerRml(this.handle, value ?? throw new ArgumentNullException(nameof(value)));
            }

            /// <summary>The value of a form control (input, select, textarea)</summary>
            public unsafe string Value
            {
                get => Native.ReadString((buffer, size) => Native.ElementGetValue(this.handle, buffer, size));
                set => Native.ElementSetValue(this.handle, value ?? throw new ArgumentNullException(nameof(value)));
            }

            public unsafe string GetAttribute(string name)
            {
                return Native.ReadString((buffer, size) => Native.ElementGetAttribute(this.handle, name, buffer, size));
            }

            public void SetAttribute(string name, string value) => Native.ElementSetAttribute(this.handle, name, value ?? throw new ArgumentNullException(nameof(value)));
            public void RemoveAttribute(string name) => Native.ElementRemoveAttribute(this.handle, name);
            public void SetClass(string name, bool active) => Native.ElementSetClass(this.handle, name, active);
            public bool IsClassSet(string name) => Native.ElementIsClassSet(this.handle, name);

            /// <summary>Set an RCSS property from its string form ("width", "50%"), false if it doesn't parse</summary>
            public bool SetProperty(string name, string value) => Native.ElementSetProperty(this.handle, name, value);
            public void RemoveProperty(string name) => Native.ElementRemoveProperty(this.handle, name);
            public bool Focus() => Native.ElementFocus(this.handle);

            /// <summary>
            /// Listen for an event ("click", "change", "mouseover"...). Dispose the listener to stop listening,
            /// it also stops when the element is destroyed
            /// </summary>
            public EventListener AddEventListener(string eventName, Action<UiEvent> handler)
            {
                if (handler == null)
                {
                    throw new ArgumentNullException(nameof(handler));
                }
                GCHandle gcHandle = GCHandle.Alloc(handler);
                ulong id = Native.ElementAddEventListener(this.handle, eventName, Native.EventCallback, Native.ReleaseCallback, GCHandle.ToIntPtr(gcHandle));
                return new EventListener(id);
            }

            public bool Equals(Element other) => other is not null && other.handle == this.handle;
            public override bool Equals(object obj) => obj is Element other && this.Equals(other);
            public override int GetHashCode() => this.handle.GetHashCode();
        }

        /// <summary>
        /// An RmlUi document
        /// </summary>
        public sealed class Document : Element
        {
            internal Document(ulong handle) : base(handle)
            {
            }

            public void Show() => Native.DocumentShow(this.handle);
            public void Hide() => Native.DocumentHide(this.handle);

            /// <summary>Close the document, its elements stop being valid</summary>
            public void Close() => Native.DocumentClose(this.handle);
        }

        /// <summary>
        /// A registered event listener
        /// </summary>
        public sealed class EventListener : IDisposable
        {
            private ulong id;

            internal EventListener(ulong id)
            {
                this.id = id;
            }

            public void Dispose()
            {
                if (this.id != 0)
                {
                    Native.RemoveEventListener(this.id);
                    this.id = 0;
                }
            }
        }

        /// <summary>
        /// A data model. Bind its variables before loading documents that use it
        /// </summary>
        public sealed class DataModel
        {
            private readonly List<GCHandle> eventHandles = new List<GCHandle>();

            public string Name { get; }

            internal DataModel(string name)
            {
                this.Name = name;
            }

            /// <summary>
            /// Bind a component of an entity as a variable, its fields become members ({{ name.field }}).
            /// The UI reads and writes the component in place
            /// </summary>
            public void BindComponent<T>(string name, Nebula.Game.Entity entity) where T : Nebula.Game.NativeComponent
            {
                uint component = Nebula.Game.ComponentManager.Instance.GetComponentId<T>();
                Native.BindComponent(this.Name, name, entity.Id, component);
            }

            /// <summary>Bind a component by its native id</summary>
            public void BindComponent(string name, ulong entityId, uint componentId)
            {
                Native.BindComponent(this.Name, name, entityId, componentId);
            }

            /// <summary>
            /// Bind a data event, used as data-event-click="name". The handler gets the element the event is on
            /// </summary>
            public void BindEvent(string name, Action<UiEvent> handler)
            {
                if (handler == null)
                {
                    throw new ArgumentNullException(nameof(handler));
                }
                GCHandle gcHandle = GCHandle.Alloc(handler);
                Native.BindDataEvent(this.Name, name, Native.EventCallback, GCHandle.ToIntPtr(gcHandle));
                this.eventHandles.Add(gcHandle);
            }

            /// <summary>Mark a variable dirty so the views using it update</summary>
            public void DirtyVariable(string name) => Native.DirtyVariable(this.Name, name);

            /// <summary>Remove the model and its bindings from the UI</summary>
            public void Remove()
            {
                Native.RemoveDataModel(this.Name);
                foreach (GCHandle gcHandle in this.eventHandles)
                {
                    gcHandle.Free();
                }
                this.eventHandles.Clear();
            }
        }

        /// <summary>
        /// Entry points of the UI
        /// </summary>
        public static unsafe class Ui
        {
            /// <summary>Load a font face (ttf, otf...), fallback faces are used for glyphs other faces lack</summary>
            public static bool LoadFontFace(string path, bool fallback = false) => Native.LoadFontFace(path, fallback);

            /// <summary>Load a document, it stays hidden until shown. Null if it fails to load</summary>
            public static Document LoadDocument(string path)
            {
                ulong document = Native.LoadDocument(path);
                return document != 0 ? new Document(document) : null;
            }

            /// <summary>Create a data model, the name has to be unique</summary>
            public static DataModel CreateDataModel(string name)
            {
                Native.CreateDataModel(name);
                return new DataModel(name);
            }

            public static void SetDebuggerVisible(bool visible) => Native.SetDebuggerVisible(visible);

            /// <summary>
            /// Sets the pixels of an image the game draws, which an element shows with src="image:name" (or
            /// decorator: image(image:name)). The pixels are RGBA8 rows from the top, with premultiplied alpha,
            /// width * height * 4 bytes. Setting it again with the same size updates the texture in place.
            /// </summary>
            public static void SetImage(string name, int width, int height, byte[] rgba)
            {
                if (rgba.Length < width * height * 4)
                {
                    throw new ArgumentException("SetImage needs width * height * 4 bytes", nameof(rgba));
                }
                fixed (byte* pixels = rgba)
                {
                    Native.SetImage(name, width, height, pixels);
                }
            }

            /// <summary>
            /// Whether the UI is running. At shutdown it stops before plugins unload, then documents, listeners
            /// and data models are already gone and nothing needs cleaning up
            /// </summary>
            public static bool IsActive => Native.IsActive();
        }
    }
}
