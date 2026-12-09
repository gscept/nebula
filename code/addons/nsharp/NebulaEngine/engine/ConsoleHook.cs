using System;
using System.IO;
using System.Text;
using Nebula;

namespace ConsoleHook
{

    public class ConsoleEvents
    {
        public static void WriteLineFunc(object sender, ConsoleWriterEventArgs e)
        {
            //Debug.Log($"{e.Value}\n");
        }

        public static void WriteFunc(object sender, ConsoleWriterEventArgs e)
        {
            Debug.Log(e.Value);
        }
    }

    public class ConsoleWriterEventArgs(string value) : EventArgs
    {
        public string Value { get; private set; } = value;
    }

    public class ConsoleWriter : TextWriter
    {
        public override Encoding Encoding => Encoding.UTF8;

        public override void Write(string value)
        {
            WriteEvent?.Invoke(this, new ConsoleWriterEventArgs(value));
            base.Write(value);
        }

        public override void WriteLine(string value)
        {
            WriteLineEvent?.Invoke(this, new ConsoleWriterEventArgs(value));
            // One write for the line and its end, as the engine puts its prefix in front of every write
            this.Write(value + this.NewLine);
        }

        public event EventHandler<ConsoleWriterEventArgs> WriteEvent;
        public event EventHandler<ConsoleWriterEventArgs> WriteLineEvent;
    }

    /// <summary>
    /// Console.Error, sent to the engine's log as a warning. Without it, a failure the runtime reports through
    /// Console.Error (a hot reload that did not apply, say) only reaches the process's stderr. A message is sent
    /// when a write ends a line, so an exception with its stack trace is one warning rather than one per frame.
    /// </summary>
    public class ErrorWriter : TextWriter
    {
        private readonly StringBuilder message = new StringBuilder();

        public override Encoding Encoding => Encoding.UTF8;

        public override void Write(char value)
        {
            _ = this.message.Append(value);
            if (value == '\n')
            {
                this.Flush();
            }
        }

        public override void Write(string value)
        {
            if (String.IsNullOrEmpty(value))
            {
                return;
            }

            _ = this.message.Append(value);
            if (value[value.Length - 1] == '\n')
            {
                this.Flush();
            }
        }

        public override void Flush()
        {
            string text = this.message.ToString().TrimEnd('\r', '\n');
            _ = this.message.Clear();
            if (text.Length > 0)
            {
                Debug.LogError(text);
            }
        }
    }

}
