// War Photographer: reads the BMP that System.MakeScreenshot writes, one row at a time.
// Owned by: Capture.
//
// Script can't read pixels from PixelRawData or ScreenshotTextureData (both are opaque pointers), so the only way to
// get at a screenshot's pixels is the file. Rows come out top-down as packed 0xRRGGBB ints whatever the file's own
// row order. Handles 24- and 32-bit uncompressed BMPs (BI_RGB, and BI_BITFIELDS with the usual BGRA layout).

class WP_BmpReader
{
	protected ref FileHandle m_File;
	protected int m_iWidth;
	protected int m_iHeight;
	protected int m_iBytesPerPixel;
	protected int m_iDataOffset;
	protected int m_iRowBytes;
	protected bool m_bTopDown;
	protected int m_iCompression;
	protected ref array<int> m_aBytes = {};

	//------------------------------------------------------------------------------------------------
	//! Open the file and read its header. Returns false (and logs why) if it isn't a BMP this reader handles.
	bool Open(string path)
	{
		m_File = FileIO.OpenFile(path, FileMode.READ);
		if (!m_File)
		{
			WP_Log.Warning("Capture: can't open " + path);
			return false;
		}

		int magic = 0;
		m_File.Read(magic, 2);
		if (magic != 0x4D42) // "BM"
		{
			WP_Log.Warning("Capture: not a BMP file: " + path);
			Close();
			return false;
		}

		m_File.Seek(10);
		m_File.Read(m_iDataOffset, 4);

		int width = 0;
		int height = 0;
		m_File.Seek(18);
		m_File.Read(width, 4);
		m_File.Read(height, 4);

		int bitsPerPixel = 0;
		m_File.Seek(28);
		m_File.Read(bitsPerPixel, 2);
		m_File.Read(m_iCompression, 4);

		m_iWidth = width;
		m_bTopDown = height < 0;
		m_iHeight = Math.AbsInt(height);
		m_iBytesPerPixel = bitsPerPixel / 8;

		if (m_iWidth <= 0 || m_iHeight <= 0 || (m_iBytesPerPixel != 3 && m_iBytesPerPixel != 4) || (m_iCompression != 0 && m_iCompression != 3))
		{
			WP_Log.Warning(string.Format("Capture: unsupported BMP %1x%2, %3 bpp, compression %4", width, height, bitsPerPixel, m_iCompression));
			Close();
			return false;
		}

		// Rows are padded to a multiple of 4 bytes
		m_iRowBytes = ((m_iWidth * m_iBytesPerPixel + 3) / 4) * 4;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Load row y (0 = top of the picture) for GetPixel. Cheaper than ReadRow when only some pixels are needed.
	bool LoadRow(int y)
	{
		if (!m_File || y < 0 || y >= m_iHeight)
			return false;

		int fileRow = y;
		if (!m_bTopDown)
			fileRow = m_iHeight - 1 - y;

		m_File.Seek(m_iDataOffset + fileRow * m_iRowBytes);
		int count = m_iWidth * m_iBytesPerPixel;
		return m_File.ReadArray(m_aBytes, 1, count) >= count;
	}

	//------------------------------------------------------------------------------------------------
	//! Pixel x of the row last loaded with LoadRow, as 0xRRGGBB.
	int GetPixel(int x)
	{
		int src = x * m_iBytesPerPixel;
		return ((m_aBytes[src + 2] & 255) << 16) | ((m_aBytes[src + 1] & 255) << 8) | (m_aBytes[src] & 255);
	}

	//------------------------------------------------------------------------------------------------
	//! Read row y (0 = top of the picture) into outRgb as 0xRRGGBB, outRgb.Count() == width afterwards.
	bool ReadRow(int y, notnull array<int> outRgb)
	{
		if (!LoadRow(y))
			return false;

		outRgb.Resize(m_iWidth);
		int src = 0;
		for (int x = 0; x < m_iWidth; x++)
		{
			int b = m_aBytes[src] & 255;
			int g = m_aBytes[src + 1] & 255;
			int r = m_aBytes[src + 2] & 255;
			outRgb[x] = (r << 16) | (g << 8) | b;
			src += m_iBytesPerPixel;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	void Close()
	{
		if (m_File)
			m_File.Close();

		m_File = null;
	}

	//------------------------------------------------------------------------------------------------
	int GetWidth()
	{
		return m_iWidth;
	}

	//------------------------------------------------------------------------------------------------
	int GetHeight()
	{
		return m_iHeight;
	}

	//------------------------------------------------------------------------------------------------
	string Describe()
	{
		return string.Format("%1x%2, %3 bytes/pixel, compression %4, top-down %5", m_iWidth, m_iHeight, m_iBytesPerPixel, m_iCompression, m_bTopDown.ToString());
	}
}
