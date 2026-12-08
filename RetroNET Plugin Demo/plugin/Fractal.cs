using System;

namespace RetroNETPluginDemo {

  /// <summary>
  /// Draws the Mandelbrot set straight into TMS9918 Graphics II tables: 256 x 192 pixels,
  /// 768 tiles, each 8-pixel line of a tile has 2 colours. The PC does all the maths and
  /// picks the best 2 colours for every 8 pixels, so the NABU only copies bytes to VRAM.
  ///
  /// Table layout matches the NABU's VRAM when the name table is 0..255 in each third:
  /// row r of tiles is bytes r * 256 .. r * 256 + 255 of both the pattern and colour tables.
  /// </summary>
  internal sealed class Fractal {

    public const int WIDTH  = 256;
    public const int HEIGHT = 192;
    public const int ROWS   = 24;

    // Home view
    const double HOME_X     = -0.6;
    const double HOME_Y     = 0.0;
    const double HOME_WIDTH = 3.4;

    // Tour zoom per frame
    const double TOUR_STEP  = 1.7;

    // TMS9918 colours (index -> RGB), used to fit 2 colours per 8 pixels
    static readonly int[] _TMS_RGB = {
      0x000000, 0x000000, 0x21C842, 0x5EDC78, 0x5455ED, 0x7D76FC, 0xD4524D, 0x42EBF5,
      0xFC5554, 0xFF7978, 0xD4C154, 0xE6CE80, 0x21B03B, 0xC95BBA, 0xCCCCCC, 0xFFFFFF
    };

    // The colour bands, looping: dark blue, light blue, cyan, white, light red, red,
    // dark red, magenta. Inside the set is black.
    static readonly byte[] _BANDS  = { 4, 5, 7, 15, 9, 8, 6, 13 };
    const byte INSIDE              = 1;

    // Bands follow the square root of the escape count, so they stay wide near the edge of
    // the set where the count climbs fast (narrow bands there turn into noise)
    internal static double BandSpacing = 1.5;

    // Famous places for the tour: centre x, centre y, how far to zoom (final width)
    static readonly double[,] _PLACES = {
      { -0.743643887037151, 0.131825904205330, 0.00002 },   // Seahorse Valley, ends on a tiny copy of the set
      { -0.101096363845620, 0.956286510809140, 0.0005  },   // Lightning Tree
      { 0.3245046418497685, 0.048551011292808, 0.002   },   // Elephant Valley
      { -0.761574000000000, -0.084759600000000, 0.0001  },  // Spiral Arms
      { -1.250660000000000, 0.020120000000000, 0.0002  },   // Scepter Valley
      { -1.754877666200000, 0.000000000000000, 0.05    },   // The biggest copy of the whole set
    };

    public static readonly string[] PLACE_NAMES = {
      "Seahorse Valley", "Lightning Tree", "Elephant Valley", "Spiral Arms", "Scepter Valley", "Mini Mandelbrot"
    };

    public readonly byte[] Patterns = new byte[6144];
    public readonly byte[] Colors   = new byte[6144];

    double _cx    = HOME_X;
    double _cy    = HOME_Y;
    double _width = HOME_WIDTH;

    int  _tourPlace = -1;
    int  _tourStep;
    bool _title;

    /// <summary>Iterations calculated for the last frame.</summary>
    public long LastIterations { get; private set; }

    /// <summary>Milliseconds the last frame took.</summary>
    public double LastMilliseconds { get; private set; }

    /// <summary>True once a frame has been drawn.</summary>
    public bool HasFrame { get; private set; }

    /// <summary>The tour place being shown, or -1 while exploring.</summary>
    public int TourPlace => _tourPlace;

    /// <summary>Zoom as a power of 2 from the home view, for the NABU to show.</summary>
    public int ZoomLevel => Math.Max(0, (int)Math.Round(Math.Log2(HOME_WIDTH / _width)));

    // ----------------------------------------------------------------------------------
    // View changes
    // ----------------------------------------------------------------------------------

    public void Home() {

      _cx        = HOME_X;
      _cy        = HOME_Y;
      _width     = HOME_WIDTH;
      _tourPlace = -1;
      _title     = false;
    }

    /// <summary>The home view with the demo's title in the caption bar.</summary>
    public void Title() {

      Home();

      _title = true;
    }

    public void Pan(int dx, int dy) {

      _tourPlace = -1;
      _title     = false;

      _cx += dx * _width / 4;
      _cy += dy * _width * 0.75 / 4;
    }

    public void Zoom(bool zoomIn) {

      _tourPlace = -1;
      _title     = false;

      if (zoomIn) {

        // Doubles run out of precision past about 1e-12
        if (_width > 1e-11)
          _width /= 2;
      } else if (_width < 8) {

        _width *= 2;
      }
    }

    /// <summary>
    /// One frame of the tour: zoom further into the current place, then move to the next.
    /// </summary>
    public void TourStep() {

      int count = _PLACES.GetLength(0);

      _title = false;

      if (_tourPlace < 0 || _width <= _PLACES[_tourPlace, 2]) {

        _tourPlace = (_tourPlace + 1) % count;
        _tourStep  = 0;
      } else {

        _tourStep++;
      }

      _cx    = _PLACES[_tourPlace, 0];
      _cy    = _PLACES[_tourPlace, 1];
      _width = Math.Max(_PLACES[_tourPlace, 2], HOME_WIDTH / Math.Pow(TOUR_STEP, _tourStep));
    }

    // ----------------------------------------------------------------------------------
    // Drawing
    // ----------------------------------------------------------------------------------

    public void Render() {

      var started = DateTime.UtcNow;

      double height  = _width * HEIGHT / WIDTH;
      double step    = _width / WIDTH;
      double left    = _cx - _width / 2;
      double top     = _cy + height / 2;
      int    maxIter = maxIterations();

      var line = new byte[8];
      Span<int> votes = stackalloc int[16];
      long iterations = 0;

      for (int y = 0; y < HEIGHT; y++) {

        double ci = top - y * step;

        for (int tx = 0; tx < 32; tx++) {

          // Colour of each of the 8 pixels in this tile line
          for (int px = 0; px < 8; px++) {

            double cr = left + (tx * 8 + px) * step;

            // 4 samples inside the pixel; the most common colour wins, which keeps the
            // chaotic edge of the set from turning into speckles
            votes.Clear();

            for (int s = 0; s < 4; s++) {

              double sr = cr + ((s & 1) == 0 ? -0.25 : 0.25) * step;
              double si = ci + ((s & 2) == 0 ? -0.25 : 0.25) * step;
              int    n  = iterate(sr, si, maxIter, out double smooth);

              iterations += n;

              votes[n >= maxIter ? INSIDE : _BANDS[(int)(Math.Sqrt(smooth) * BandSpacing) % _BANDS.Length]]++;
            }

            int best = 0;

            for (int c = 1; c < 16; c++) {

              if (votes[c] > votes[best])
                best = c;
            }

            line[px] = (byte)best;
          }

          fitTwoColours(line, out byte pattern, out byte colour);

          int offset = ((y >> 3) * 32 + tx) * 8 + (y & 7);

          Patterns[offset] = pattern;
          Colors[offset]   = colour;
        }
      }

      LastIterations   = iterations;
      LastMilliseconds = (DateTime.UtcNow - started).TotalMilliseconds;
      HasFrame         = true;

      // The caption bar on the bottom tile row: the PC draws the text too
      string magnification = "x" + magnificationText(HOME_WIDTH / _width);

      if (_title)
        drawCaption("RETRONET PLUGIN DEMO", "PRESS ANY KEY");
      else if (_tourPlace >= 0)
        drawCaption(PLACE_NAMES[_tourPlace].ToUpperInvariant(), magnification + "  ESC");
      else
        drawCaption("ARROWS MOVE  Z IN  X OUT  T TOUR", magnification + "  ESC");
    }

    static string magnificationText(double m) {

      var inv = System.Globalization.CultureInfo.InvariantCulture;

      if (m < 1_000_000)
        return Math.Round(m).ToString("N0", inv);

      if (m < 1_000_000_000)
        return (m / 1_000_000).ToString("0.#", inv) + " MILLION";

      return (m / 1_000_000_000).ToString("0.#", inv) + " BILLION";
    }

    // White text on black across tile row 23. left is drawn from the left edge and right is
    // right-aligned. Glyphs are 6 pixels wide, so they don't line up with the 8-pixel tiles:
    // build each pixel line as 256 bits, then cut it into tiles.
    void drawCaption(string left, string right) {

      const int ROW = 23;

      var bits = new bool[WIDTH];

      for (int gy = 0; gy < 8; gy++) {

        Array.Clear(bits);

        putText(bits, left, 2, gy);
        putText(bits, right, WIDTH - 2 - right.Length * Font.GLYPH_WIDTH, gy);

        for (int tx = 0; tx < 32; tx++) {

          byte pattern = 0;

          for (int px = 0; px < 8; px++) {

            if (bits[tx * 8 + px])
              pattern |= (byte)(0x80 >> px);
          }

          int offset = (ROW * 32 + tx) * 8 + gy;

          Patterns[offset] = pattern;
          Colors[offset]   = 0xF1;
        }
      }
    }

    static void putText(bool[] bits, string text, int x, int gy) {

      foreach (var ch in text) {

        int c = ch < 32 || ch > 127 ? '?' : ch;
        byte row = Font.ASCII[(c - 32) * 8 + gy];

        for (int px = 0; px < Font.GLYPH_WIDTH; px++) {

          int sx = x + px;

          if (sx >= 0 && sx < WIDTH && (row & (0x80 >> px)) != 0)
            bits[sx] = true;
        }

        x += Font.GLYPH_WIDTH;
      }
    }

    int maxIterations() {

      double depth = Math.Log2(HOME_WIDTH / _width);

      return (int)Math.Clamp(100 + depth * 45, 100, 2500);
    }

    // z = z^2 + c until it escapes. Returns the iteration count and a smooth (fractional)
    // count for nicer bands.
    static int iterate(double cr, double ci, int maxIter, out double smooth) {

      // Skip the two biggest areas inside the set: the main cardioid and the period-2 bulb
      double q = (cr - 0.25) * (cr - 0.25) + ci * ci;

      if (q * (q + (cr - 0.25)) <= 0.25 * ci * ci || (cr + 1) * (cr + 1) + ci * ci <= 0.0625) {

        smooth = 0;

        return maxIter;
      }

      double zr = 0, zi = 0, zr2 = 0, zi2 = 0;
      int    n  = 0;

      while (n < maxIter && zr2 + zi2 <= 65536) {

        zi  = 2 * zr * zi + ci;
        zr  = zr2 - zi2 + cr;
        zr2 = zr * zr;
        zi2 = zi * zi;
        n++;
      }

      if (n >= maxIter) {

        smooth = 0;

        return n;
      }

      // Continuous escape count
      smooth = n + 1 - Math.Log2(Math.Log2(zr2 + zi2) / 2);

      if (smooth < 0)
        smooth = 0;

      return n;
    }

    // Graphics II allows 2 colours per 8 pixels: keep the 2 most common and give every
    // other pixel whichever of the 2 is closer.
    static void fitTwoColours(byte[] line, out byte pattern, out byte colour) {

      Span<int> counts = stackalloc int[16];

      for (int i = 0; i < 8; i++)
        counts[line[i]]++;

      int first = -1, second = -1;

      for (int c = 0; c < 16; c++) {

        if (counts[c] == 0)
          continue;

        if (first < 0 || counts[c] > counts[first]) {

          second = first;
          first  = c;
        } else if (second < 0 || counts[c] > counts[second]) {

          second = c;
        }
      }

      if (second < 0)
        second = first;

      pattern = 0;

      for (int i = 0; i < 8; i++) {

        int  c  = line[i];
        bool fg = c == first || (c != second && distance(c, first) <= distance(c, second));

        if (fg)
          pattern |= (byte)(0x80 >> i);
      }

      colour = (byte)((first << 4) | second);
    }

    static int distance(int a, int b) {

      int ra = _TMS_RGB[a], rb = _TMS_RGB[b];
      int dr = ((ra >> 16) & 0xff) - ((rb >> 16) & 0xff);
      int dg = ((ra >> 8) & 0xff) - ((rb >> 8) & 0xff);
      int db = (ra & 0xff) - (rb & 0xff);

      return dr * dr + dg * dg + db * db;
    }
  }
}
