using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using NABU.IA.PluginSDK;

// RetroNET Plugin Demo's id, registered on nabu.ca
[assembly: NabuPluginId(0x0001)]

namespace RetroNETPluginDemo {

  /// <summary>
  /// The RetroNET Plugin Demo plugin. Created once per adapter and shared by every NABU.
  /// Shows what a plugin can do for a NABU: heavy maths (fractals), the internet
  /// (Wikipedia) and the PC itself (system info, shared counters).
  /// </summary>
  public sealed class DemoPlugin : NabuPlugin {

    // Shared by every NABU on this adapter, so they're updated with Interlocked
    internal static int  ActiveNabus;
    internal static long FramesDrawn;

    internal static INabuPluginHost Host;

    public override string Name => "RetroNET Plugin Demo";

    public override string Description => "Fractals, Wikipedia and PC info for the RetroNET Plugin Demo.";

    public override void OnLoaded(INabuPluginHost host) {

      Host = host;

      host.Log($"RetroNET Plugin Demo v{host.PluginVersion} loaded on Internet Adapter v{host.AdapterVersion}");
    }

    public override NabuPluginSession CreateSession(INabuConnection connection) {

      Interlocked.Increment(ref ActiveNabus);

      return new DemoSession(connection);
    }
  }

  /// <summary>
  /// One NABU's session. The protocol, everything after 0xF2 0x01 0x00:
  ///
  ///   0x00 PING                         -> 0x55
  ///   0x01 ECHO    [len u8] [len bytes] -> [len u8] [the same bytes]
  ///   0x02 TIME                         -> [year u16] [month u8] [day u8] [hour u8] [minute u8] [second u8]
  ///   0x03 COUNTER                      -> [count u16]  (counts up per NABU, back to 0 on reset)
  ///
  ///   0x10 VIEW    [action u8]          -> [zoom u8] [place u8]   draws a new fractal frame
  ///        action: 0 home, 1 left, 2 right, 3 up, 4 down, 5 zoom in, 6 zoom out, 7 tour step,
  ///                8 title screen (home view with the demo's name)
  ///        zoom: power of 2 from the home view. place: tour place 0-5, 0xFF while exploring
  ///   0x11 ROW     [row u8]             -> [256 pattern bytes] [256 colour bytes]
  ///        row 0-23 of the Graphics II frame: VRAM patterns + row * 256, colours + row * 256
  ///
  ///   0x20 WEB     [what u8]            -> [1]   starts a fetch: 0 today in history, 1 random article
  ///   0x21 STATUS                       -> [state u8]   0 working, 1 ready, 2 failed (the text says why)
  ///   0x22 LINES                        -> [count u16]  lines of text ready
  ///   0x23 LINE    [index u16]          -> [len u8] [len bytes]  one line, at most 38 characters
  ///
  ///   0x30 PCINFO                       -> [1]   fills the text with facts about the PC
  /// </summary>
  internal sealed class DemoSession : NabuPluginSession {

    // Echo sample commands (kept so the examples in RetroNET-Plugin.h work with this plugin)
    const byte CMD_PING    = 0x00;
    const byte CMD_ECHO    = 0x01;
    const byte CMD_TIME    = 0x02;
    const byte CMD_COUNTER = 0x03;

    // Fractal
    const byte CMD_VIEW    = 0x10;
    const byte CMD_ROW     = 0x11;

    // Text
    const byte CMD_WEB     = 0x20;
    const byte CMD_STATUS  = 0x21;
    const byte CMD_LINES   = 0x22;
    const byte CMD_LINE    = 0x23;
    const byte CMD_PCINFO  = 0x30;

    const byte STATE_WORKING = 0;
    const byte STATE_READY   = 1;
    const byte STATE_FAILED  = 2;

    readonly Fractal _fractal = new Fractal();
    readonly object  _lock    = new object();

    ushort       _counter;
    List<string> _text      = new List<string>();
    byte         _state     = STATE_READY;
    int          _fetchId;
    long         _bytesSent;

    internal DemoSession(INabuConnection connection) : base(connection) {

    }

    public override void HandleCommand() {

      var cmd = Connection.ReadByte();

      switch (cmd) {

        case CMD_PING:
          send(0x55);
          break;

        case CMD_ECHO:
          echo();
          break;

        case CMD_TIME:
          time();
          break;

        case CMD_COUNTER:
          _counter++;
          send((byte)(_counter & 0xff), (byte)(_counter >> 8));
          break;

        case CMD_VIEW:
          view(Connection.ReadByte());
          break;

        case CMD_ROW:
          row(Connection.ReadByte());
          break;

        case CMD_WEB:
          web(Connection.ReadByte());
          break;

        case CMD_STATUS:

          lock (_lock)
            send(_state);

          break;

        case CMD_LINES:
          lines();
          break;

        case CMD_LINE:
          line(Connection.ReadUInt16());
          break;

        case CMD_PCINFO:
          pcInfo();
          send(1);
          break;

        default:
          // The NABU sent something we don't know. Throwing logs it and clears the input.
          throw new InvalidOperationException($"Unknown command 0x{cmd:X2}");
      }
    }

    // Every reply goes out in one write
    void send(params byte[] data) {

      _bytesSent += data.Length;

      Connection.WriteBytes(data);
    }

    // ----------------------------------------------------------------------------------
    // Echo sample commands
    // ----------------------------------------------------------------------------------

    void echo() {

      var len  = Connection.ReadByte();
      var data = Connection.ReadBytes(len);
      var reply = new byte[len + 1];

      reply[0] = len;

      Buffer.BlockCopy(data, 0, reply, 1, len);

      send(reply);
    }

    void time() {

      var now = DateTime.Now;

      send(
        (byte)(now.Year & 0xff),
        (byte)(now.Year >> 8),
        (byte)now.Month,
        (byte)now.Day,
        (byte)now.Hour,
        (byte)now.Minute,
        (byte)now.Second);
    }

    // ----------------------------------------------------------------------------------
    // Fractal
    // ----------------------------------------------------------------------------------

    void view(byte action) {

      switch (action) {

        case 0: _fractal.Home(); break;
        case 1: _fractal.Pan(-1, 0); break;
        case 2: _fractal.Pan(1, 0); break;
        case 3: _fractal.Pan(0, 1); break;
        case 4: _fractal.Pan(0, -1); break;
        case 5: _fractal.Zoom(true); break;
        case 6: _fractal.Zoom(false); break;
        case 7: _fractal.TourStep(); break;
        case 8: _fractal.Title(); break;
      }

      _fractal.Render();

      Interlocked.Increment(ref DemoPlugin.FramesDrawn);

      var place = _fractal.TourPlace < 0 ? (byte)0xff : (byte)_fractal.TourPlace;

      send((byte)Math.Min(255, _fractal.ZoomLevel), place);
    }

    void row(byte r) {

      if (!_fractal.HasFrame)
        _fractal.Render();

      var reply = new byte[512];

      if (r < Fractal.ROWS) {

        Buffer.BlockCopy(_fractal.Patterns, r * 256, reply, 0, 256);
        Buffer.BlockCopy(_fractal.Colors, r * 256, reply, 256, 256);
      }

      send(reply);
    }

    // ----------------------------------------------------------------------------------
    // Text: Wikipedia and PC info
    // ----------------------------------------------------------------------------------

    // Web requests take a while, so they run in the background: the NABU starts one, then
    // asks for the status until it's ready. HandleCommand never waits on the internet.
    void web(byte what) {

      int id;

      lock (_lock) {

        id     = ++_fetchId;
        _state = STATE_WORKING;
        _text  = new List<string>();
      }

      Task.Run(async () => {

        List<string> result;
        byte         state;

        try {

          result = what == 0 ? await WebText.TodayInHistoryAsync() : await WebText.RandomArticleAsync();
          state  = STATE_READY;
        } catch (Exception ex) {

          result = new List<string>() { "COULDN'T REACH WIKIPEDIA", "" };

          WebText.Wrap("The PC running the Internet Adapter needs to be online. " + ex.Message, result);

          state = STATE_FAILED;

          Connection.Log("Wikipedia request failed: " + ex.Message);
        }

        lock (_lock) {

          // A newer request replaced this one
          if (id != _fetchId)
            return;

          _text  = result;
          _state = state;
        }
      });

      send(1);
    }

    void lines() {

      int count;

      lock (_lock)
        count = _state == STATE_WORKING ? 0 : _text.Count;

      send((byte)(count & 0xff), (byte)(count >> 8));
    }

    void line(ushort index) {

      string text = "";

      lock (_lock) {

        if (_state != STATE_WORKING && index < _text.Count)
          text = _text[index];
      }

      if (text.Length > WebText.LINE_WIDTH)
        text = text.Substring(0, WebText.LINE_WIDTH);

      var reply = new byte[text.Length + 1];

      reply[0] = (byte)text.Length;

      for (int i = 0; i < text.Length; i++)
        reply[i + 1] = (byte)text[i];

      send(reply);
    }

    void pcInfo() {

      var host  = DemoPlugin.Host;
      var lines = new List<string>();
      var now   = DateTime.Now;

      lines.Add("THE PC BEHIND YOUR NABU");
      lines.Add("");
      lines.Add("This plugin is a C# program running");
      lines.Add("inside the Internet Adapter on:");
      lines.Add("");
      WebText.Wrap("  " + RuntimeInformation.OSDescription.Trim(), lines);
      lines.Add(FormattableString.Invariant($"  {RuntimeInformation.OSArchitecture} with {Environment.ProcessorCount} CPU threads"));
      lines.Add(FormattableString.Invariant($"  .NET {Environment.Version}"));
      lines.Add(FormattableString.Invariant($"  PC clock: {now:yyyy-MM-dd HH:mm:ss}"));

      if (host != null) {

        lines.Add(FormattableString.Invariant($"  Internet Adapter v{host.AdapterVersion}"));
        lines.Add(FormattableString.Invariant($"  Plugin v{host.PluginVersion}"));
      }

      lines.Add("");
      lines.Add(FormattableString.Invariant($"NABUs using this plugin now: {Volatile.Read(ref DemoPlugin.ActiveNabus)}"));
      lines.Add(FormattableString.Invariant($"Fractals drawn for all NABUs: {Interlocked.Read(ref DemoPlugin.FramesDrawn)}"));
      lines.Add(FormattableString.Invariant($"Bytes this plugin sent you: {_bytesSent}"));

      // The last fractal, compared with doing it on the NABU itself
      if (_fractal.HasFrame) {

        // A Z80 doing 32-bit fixed point maths needs about 1 ms per iteration
        double nabuSeconds = _fractal.LastIterations / 1000.0;

        lines.Add("");
        lines.Add("YOUR LAST FRACTAL");
        lines.Add(FormattableString.Invariant($"  {_fractal.LastIterations:N0} iterations"));
        lines.Add(FormattableString.Invariant($"  The PC took {_fractal.LastMilliseconds:0} ms."));
        WebText.Wrap("  A NABU doing the same maths in fast assembly would need about " + friendlyTime(nabuSeconds) + ".", lines);
      }

      lock (_lock) {

        _fetchId++;
        _text  = lines;
        _state = STATE_READY;
      }
    }

    static string friendlyTime(double seconds) {

      if (seconds < 120)
        return FormattableString.Invariant($"{seconds:0} seconds");

      if (seconds < 7200)
        return FormattableString.Invariant($"{seconds / 60:0} minutes");

      return FormattableString.Invariant($"{seconds / 3600:0.0} hours");
    }

    // ----------------------------------------------------------------------------------
    // Lifecycle
    // ----------------------------------------------------------------------------------

    // The NABU was reset: a new program is running
    public override void OnNabuReset() {

      _counter = 0;

      _fractal.Home();
    }

    public override void OnDisconnected() {

      Interlocked.Decrement(ref DemoPlugin.ActiveNabus);
    }
  }
}
