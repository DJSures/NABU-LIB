using System;
using System.Collections.Generic;
using System.Net.Http;
using System.Text;
using System.Text.Json;
using System.Threading.Tasks;

namespace RetroNETPluginDemo {

  /// <summary>
  /// Fetches text from Wikipedia and turns it into short ASCII lines the NABU can show in
  /// 40-column text mode.
  /// </summary>
  internal static class WebText {

    public const int LINE_WIDTH = 38;

    // One client for every NABU. HttpClient is safe to share between threads.
    static readonly HttpClient _http = makeClient();

    static readonly string[] _MONTHS = {
      "JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE",
      "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"
    };

    static HttpClient makeClient() {

      var http = new HttpClient() { Timeout = TimeSpan.FromSeconds(15) };

      // Wikimedia asks every client to say who it is
      http.DefaultRequestHeaders.UserAgent.ParseAdd("RetroNET-Plugin-Demo/1.0 (+https://nabu.ca/plugins/0x0001)");

      return http;
    }

    // ----------------------------------------------------------------------------------
    // Wikipedia
    // ----------------------------------------------------------------------------------

    /// <summary>Events that happened on today's date, from Wikipedia's "On this day".</summary>
    public static async Task<List<string>> TodayInHistoryAsync() {

      var now  = DateTime.Now;
      var url  = $"https://en.wikipedia.org/api/rest_v1/feed/onthisday/selected/{now.Month:00}/{now.Day:00}";
      var json = await _http.GetStringAsync(url);
      var doc  = JsonDocument.Parse(json);

      var lines = new List<string>();

      lines.Add($"ON THIS DAY: {_MONTHS[now.Month - 1]} {now.Day}");
      lines.Add("");

      if (doc.RootElement.TryGetProperty("selected", out var events)) {

        foreach (var e in events.EnumerateArray()) {

          var year = e.TryGetProperty("year", out var y) ? y.ToString() : "?";
          var text = e.TryGetProperty("text", out var t) ? t.GetString() : "";

          Wrap($"{year}: {text}", lines);
          lines.Add("");
        }
      }

      lines.Add("Live from en.wikipedia.org");

      return lines;
    }

    /// <summary>A random article's summary.</summary>
    public static async Task<List<string>> RandomArticleAsync() {

      var json = await _http.GetStringAsync("https://en.wikipedia.org/api/rest_v1/page/random/summary");
      var doc  = JsonDocument.Parse(json);
      var root = doc.RootElement;

      var title       = root.TryGetProperty("title", out var ti) ? ti.GetString() : "";
      var description = root.TryGetProperty("description", out var de) ? de.GetString() : "";
      var extract     = root.TryGetProperty("extract", out var ex) ? ex.GetString() : "";

      var lines = new List<string>();

      lines.Add("RANDOM WIKIPEDIA ARTICLE");
      lines.Add("");
      Wrap(toAscii(title).ToUpperInvariant(), lines);

      if (!string.IsNullOrWhiteSpace(description))
        Wrap("(" + description + ")", lines);

      lines.Add("");

      // Keep paragraphs apart
      foreach (var paragraph in (extract ?? "").Split('\n')) {

        if (string.IsNullOrWhiteSpace(paragraph))
          continue;

        Wrap(paragraph, lines);
        lines.Add("");
      }

      lines.Add("Live from en.wikipedia.org");

      return lines;
    }

    // ----------------------------------------------------------------------------------
    // Text helpers
    // ----------------------------------------------------------------------------------

    /// <summary>Word-wraps text to LINE_WIDTH columns of plain ASCII.</summary>
    public static void Wrap(string text, List<string> lines) {

      var words = toAscii(text).Split(' ', StringSplitOptions.RemoveEmptyEntries);
      var line  = new StringBuilder();

      foreach (var word in words) {

        var w = word;

        // A word longer than a line is split
        while (w.Length > LINE_WIDTH) {

          if (line.Length > 0) {

            lines.Add(line.ToString());
            line.Clear();
          }

          lines.Add(w.Substring(0, LINE_WIDTH));
          w = w.Substring(LINE_WIDTH);
        }

        if (line.Length > 0 && line.Length + 1 + w.Length > LINE_WIDTH) {

          lines.Add(line.ToString());
          line.Clear();
        }

        if (line.Length > 0)
          line.Append(' ');

        line.Append(w);
      }

      if (line.Length > 0)
        lines.Add(line.ToString());
    }

    // Accented letters and fancy punctuation the NABU's font doesn't have
    static readonly Dictionary<char, string> _ASCII = buildAsciiMap();

    static Dictionary<char, string> buildAsciiMap() {

      var map = new Dictionary<char, string>();

      void add(string from, string to) {

        foreach (var c in from)
          map[c] = to;
      }

      add("àáâãäåāăą", "a"); add("ÀÁÂÃÄÅĀĂĄ", "A");
      add("çćčĉ", "c");      add("ÇĆČĈ", "C");
      add("ďđ", "d");        add("ĎĐ", "D");
      add("èéêëēėęě", "e");  add("ÈÉÊËĒĖĘĚ", "E");
      add("ğģ", "g");        add("ĞĢ", "G");
      add("ìíîïīį", "i");    add("ÌÍÎÏĪĮİ", "I");
      add("ľłĺ", "l");       add("ĽŁĹ", "L");
      add("ñńňņ", "n");      add("ÑŃŇŅ", "N");
      add("òóôõöøōő", "o");  add("ÒÓÔÕÖØŌŐ", "O");
      add("řŕ", "r");        add("ŘŔ", "R");
      add("śšşș", "s");      add("ŚŠŞȘ", "S");
      add("ťţț", "t");       add("ŤŢȚ", "T");
      add("ùúûüūůűų", "u");  add("ÙÚÛÜŪŮŰŲ", "U");
      add("ýÿ", "y");        add("ÝŸ", "Y");
      add("źžż", "z");       add("ŹŽŻ", "Z");
      add("ß", "ss"); add("æ", "ae"); add("Æ", "AE"); add("œ", "oe"); add("Œ", "OE");
      add("‘’‚′`´", "'"); add("“”„″", "\""); add("–—―−", "-"); add("…", "...");
      add("    \t\r", " "); add("•·", "*"); add("°", " deg");
      add("×", "x"); add("½", "1/2"); add("¼", "1/4"); add("¾", "3/4");

      return map;
    }

    static string toAscii(string s) {

      if (string.IsNullOrEmpty(s))
        return string.Empty;

      var sb = new StringBuilder(s.Length);

      foreach (var c in s) {

        if (c >= 32 && c < 127)
          sb.Append(c);
        else if (_ASCII.TryGetValue(c, out var r))
          sb.Append(r);
        else if (c == '\n')
          sb.Append(' ');

        // Anything else (Greek, CJK, symbols) is left out
      }

      return sb.ToString();
    }
  }
}
