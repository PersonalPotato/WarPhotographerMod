// War Photographer: writes a WP_Image as a DDS texture the UI can load, a few rows per Step().
// Owned by: Capture.
//
// Two formats:
//   BC1 (DXT1, tagged sRGB): 4 bits per pixel, 960x640 is 300 KB. The plan's format for storing, sending and showing photos.
//   RGBA: uncompressed 32 bits per pixel, 960x640 is 2.4 MB. Known to load (Hubert Photo Reporter shows photos this
//         way), kept as the fallback.
// The BC1 encoder is the plain bounding-box fit: per 4x4 block, the brightest and darkest corners of the colour box
// are the two end colours, and each pixel takes the nearest of the four palette colours. Simple, cheap in script,
// and good enough for a photo seen at UI size.

enum WP_EDdsFormat
{
	BC1,
	RGBA
}

class WP_DdsWriteJob
{
	protected ref WP_Image m_Image;
	protected WP_EDdsFormat m_eFormat;
	protected ref FileHandle m_File;
	protected int m_iNextRow;			//!< pixel row for RGBA, block row for BC1
	protected int m_iRows;
	protected bool m_bFailed;
	protected ref array<int> m_aOut = {};
	protected ref array<int> m_aBlock = {};

	//------------------------------------------------------------------------------------------------
	void WP_DdsWriteJob(notnull WP_Image image, string path, WP_EDdsFormat format)
	{
		m_Image = image;
		m_eFormat = format;
		m_aBlock.Resize(16);

		if (format == WP_EDdsFormat.BC1)
			m_iRows = (image.m_iHeight + 3) / 4;
		else
			m_iRows = image.m_iHeight;

		m_File = FileIO.OpenFile(path, FileMode.WRITE);
		if (!m_File)
		{
			WP_Log.Warning("Capture: can't write " + path);
			m_bFailed = true;
			return;
		}

		WriteHeader();
	}

	//------------------------------------------------------------------------------------------------
	//! Work for up to budgetMs. Returns true once the file is complete and closed (or failed: see HasFailed).
	bool Step(int budgetMs)
	{
		if (m_bFailed)
			return true;

		int started = System.GetTickCount();
		while (m_iNextRow < m_iRows)
		{
			if (m_eFormat == WP_EDdsFormat.BC1)
				WriteBlockRow(m_iNextRow);
			else
				WritePixelRow(m_iNextRow);

			m_iNextRow++;
			if (System.GetTickCount() - started >= budgetMs)
				break;
		}

		if (m_iNextRow < m_iRows)
			return false;

		m_File.Close();
		m_File = null;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	bool HasFailed()
	{
		return m_bFailed;
	}

	//------------------------------------------------------------------------------------------------
	//! 4-byte magic + the 124-byte DDS_HEADER.
	protected void WriteHeader()
	{
		int width = m_Image.m_iWidth;
		int height = m_Image.m_iHeight;
		bool bc1 = m_eFormat == WP_EDdsFormat.BC1;

		int flags = 0x1 | 0x2 | 0x4 | 0x1000; // CAPS | HEIGHT | WIDTH | PIXELFORMAT
		int pitchOrSize;
		if (bc1)
		{
			flags = flags | 0x80000; // LINEARSIZE
			pitchOrSize = ((width + 3) / 4) * ((height + 3) / 4) * 8;
		}
		else
		{
			flags = flags | 0x8; // PITCH
			pitchOrSize = width * 4;
		}

		m_File.Write(0x20534444, 4); // "DDS "
		m_File.Write(124, 4);
		m_File.Write(flags, 4);
		m_File.Write(height, 4);
		m_File.Write(width, 4);
		m_File.Write(pitchOrSize, 4);
		m_File.Write(0, 4); // depth
		m_File.Write(0, 4); // mip map count (none)
		for (int reserved = 0; reserved < 11; reserved++)
		{
			m_File.Write(0, 4);
		}

		// DDS_PIXELFORMAT
		m_File.Write(32, 4);
		if (bc1)
		{
			m_File.Write(0x4, 4); // FOURCC
			m_File.Write(WP_DdsHeader.FOURCC_DX10, 4); // the format is in the extra header below
			m_File.Write(0, 4);
			m_File.Write(0, 4);
			m_File.Write(0, 4);
			m_File.Write(0, 4);
			m_File.Write(0, 4);
		}
		else
		{
			m_File.Write(0x41, 4); // RGB | ALPHAPIXELS
			m_File.Write(0, 4);
			m_File.Write(32, 4);
			m_File.Write(0x00FF0000, 4);
			m_File.Write(0x0000FF00, 4);
			m_File.Write(0x000000FF, 4);
			m_File.Write(255 << 24, 4);
		}

		m_File.Write(0x1000, 4); // caps: TEXTURE
		m_File.Write(0, 4);
		m_File.Write(0, 4);
		m_File.Write(0, 4);
		m_File.Write(0, 4);

		if (!bc1)
			return;

		// DDS_HEADER_DXT10. Plain "DXT1" has no colour space, so the UI took the pixels as linear light and drew photos
		// far too bright (PC test: average 81 in the file, 142 on screen). Tagged sRGB they match the file.
		m_File.Write(WP_DdsHeader.DXGI_BC1_SRGB, 4);
		m_File.Write(3, 4); // 2D texture
		m_File.Write(0, 4);
		m_File.Write(1, 4); // array size
		m_File.Write(0, 4);
	}

	//------------------------------------------------------------------------------------------------
	protected void WritePixelRow(int y)
	{
		int width = m_Image.m_iWidth;
		int rowBase = y * width;
		int alpha = 255 << 24;
		m_aOut.Resize(width);
		for (int x = 0; x < width; x++)
		{
			m_aOut[x] = alpha | m_Image.m_aPixels[rowBase + x];
		}

		m_File.WriteArray(m_aOut, 4, width);
	}

	//------------------------------------------------------------------------------------------------
	protected void WriteBlockRow(int by)
	{
		int width = m_Image.m_iWidth;
		int height = m_Image.m_iHeight;
		int blocks = (width + 3) / 4;
		m_aOut.Resize(blocks * 2);

		for (int bx = 0; bx < blocks; bx++)
		{
			int minR = 255;
			int minG = 255;
			int minB = 255;
			int maxR = 0;
			int maxG = 0;
			int maxB = 0;

			for (int i = 0; i < 16; i++)
			{
				int py = by * 4 + i / 4;
				int px = bx * 4 + (i & 3);
				if (py >= height)
					py = height - 1;
				if (px >= width)
					px = width - 1;

				int c = m_Image.m_aPixels[py * width + px];
				m_aBlock[i] = c;
				int r = (c >> 16) & 255;
				int g = (c >> 8) & 255;
				int b = c & 255;
				// Math.Min/Max are float-only, so compare by hand
				if (r < minR)
					minR = r;
				if (g < minG)
					minG = g;
				if (b < minB)
					minB = b;
				if (r > maxR)
					maxR = r;
				if (g > maxG)
					maxG = g;
				if (b > maxB)
					maxB = b;
			}

			int c0 = ((maxR >> 3) << 11) | ((maxG >> 2) << 5) | (maxB >> 3);
			int c1 = ((minR >> 3) << 11) | ((minG >> 2) << 5) | (minB >> 3);
			int indices = 0;

			if (c0 != c1)
			{
				// Four-colour mode needs c0 > c1
				if (c0 < c1)
				{
					int swap = c0;
					c0 = c1;
					c1 = swap;
				}

				// Palette as the decoder will see it
				int r0 = ((c0 >> 11) & 31) * 255 / 31;
				int g0 = ((c0 >> 5) & 63) * 255 / 63;
				int b0 = (c0 & 31) * 255 / 31;
				int r1 = ((c1 >> 11) & 31) * 255 / 31;
				int g1 = ((c1 >> 5) & 63) * 255 / 63;
				int b1 = (c1 & 31) * 255 / 31;
				int r2 = (2 * r0 + r1) / 3;
				int g2 = (2 * g0 + g1) / 3;
				int b2 = (2 * b0 + b1) / 3;
				int r3 = (r0 + 2 * r1) / 3;
				int g3 = (g0 + 2 * g1) / 3;
				int b3 = (b0 + 2 * b1) / 3;

				for (int p = 0; p < 16; p++)
				{
					int pc = m_aBlock[p];
					int pr = (pc >> 16) & 255;
					int pg = (pc >> 8) & 255;
					int pb = pc & 255;

					int d0 = (pr - r0) * (pr - r0) + (pg - g0) * (pg - g0) + (pb - b0) * (pb - b0);
					int d1 = (pr - r1) * (pr - r1) + (pg - g1) * (pg - g1) + (pb - b1) * (pb - b1);
					int d2 = (pr - r2) * (pr - r2) + (pg - g2) * (pg - g2) + (pb - b2) * (pb - b2);
					int d3 = (pr - r3) * (pr - r3) + (pg - g3) * (pg - g3) + (pb - b3) * (pb - b3);

					int best = 0;
					int bestDist = d0;
					if (d1 < bestDist)
					{
						best = 1;
						bestDist = d1;
					}
					if (d2 < bestDist)
					{
						best = 2;
						bestDist = d2;
					}
					if (d3 < bestDist)
						best = 3;

					indices = indices | (best << (2 * p));
				}
			}

			m_aOut[bx * 2] = c0 | (c1 << 16);
			m_aOut[bx * 2 + 1] = indices;
		}

		m_File.WriteArray(m_aOut, 4, blocks * 2);
	}
}
