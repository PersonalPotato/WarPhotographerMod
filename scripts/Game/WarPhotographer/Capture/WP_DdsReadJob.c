// War Photographer: reads our own BC1 DDS files back, checks DDS headers, and decodes BC1 into a WP_Image.
// Owned by: Capture.
//
// A DDS file is a whole number of 4-byte ints (148-byte header, 8-byte blocks), so files are read, sent and checked
// as array<int>. Ints are little-endian, as FileHandle.ReadArray/WriteArray see them.

class WP_DdsHeader
{
	static const int MAGIC = 0x20534444;	// "DDS "
	static const int FOURCC_DX10 = 0x30315844;
	static const int DXGI_BC1_SRGB = 72;
	static const int HEADER_INTS = 37;		// magic + 124-byte header + 20-byte DX10 header

	//------------------------------------------------------------------------------------------------
	//! True if ints starts with a BC1 DDS header of a sane size (both sides 4 to maxSide, multiples of 4). Gives the
	//! size, and the int count the whole file must have.
	static bool CheckBc1(notnull array<int> ints, int maxSide, out int width, out int height, out int totalInts)
	{
		width = 0;
		height = 0;
		totalInts = 0;
		if (ints.Count() < HEADER_INTS)
			return false;

		if (ints[0] != MAGIC || ints[1] != 124)
			return false;

		// Pixel format: size 32 at byte 76 (int 19), FOURCC flag at int 20, the code at int 21
		if (ints[19] != 32 || (ints[20] & 0x4) == 0 || ints[21] != FOURCC_DX10 || ints[32] != DXGI_BC1_SRGB)
			return false;

		height = ints[3];
		width = ints[4];
		if (width < 4 || height < 4 || width > maxSide || height > maxSide)
			return false;

		if ((width & 3) != 0 || (height & 3) != 0)
			return false;

		// 8 bytes (2 ints) per 4x4 block
		totalInts = HEADER_INTS + (width / 4) * (height / 4) * 2;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Simple running hash, the same on every machine, to check an image arrived whole.
	static int Checksum(notnull array<int> ints, int hash = 17)
	{
		foreach (int value : ints)
		{
			hash = hash * 31 + value;
		}

		return hash;
	}

	//------------------------------------------------------------------------------------------------
	//! Read a whole file as ints. False if it can't be opened or its length isn't a multiple of 4.
	static bool ReadFile(string path, notnull array<int> ints)
	{
		ints.Clear();
		FileHandle file = FileIO.OpenFile(path, FileMode.READ);
		if (!file)
			return false;

		int length = file.GetLength();
		if (length <= 0 || (length & 3) != 0)
		{
			file.Close();
			return false;
		}

		ints.Resize(length / 4);
		// ReadArray returns bytes read, not elements
		int read = file.ReadArray(ints, 4, length / 4);
		file.Close();
		return read == length;
	}

	//------------------------------------------------------------------------------------------------
	static bool WriteFile(string path, notnull array<int> ints)
	{
		FileHandle file = FileIO.OpenFile(path, FileMode.WRITE);
		if (!file)
			return false;

		file.WriteArray(ints, 4, ints.Count());
		file.Close();
		return true;
	}
}

//! Decodes a BC1 DDS (as ints) into a WP_Image, a block row at a time per Step().
class WP_DdsReadJob
{
	protected ref array<int> m_aInts;
	protected ref WP_Image m_Image;
	protected int m_iBlocksX;
	protected int m_iBlocksY;
	protected int m_iNextRow;
	protected bool m_bFailed;
	protected ref array<int> m_aPalette = {};

	//------------------------------------------------------------------------------------------------
	void WP_DdsReadJob(notnull array<int> ints, int maxSide)
	{
		m_aInts = ints;
		m_aPalette.Resize(4);

		int width, height, totalInts;
		if (!WP_DdsHeader.CheckBc1(ints, maxSide, width, height, totalInts) || ints.Count() < totalInts)
		{
			m_bFailed = true;
			return;
		}

		m_Image = new WP_Image(width, height);
		m_iBlocksX = width / 4;
		m_iBlocksY = height / 4;
	}

	//------------------------------------------------------------------------------------------------
	//! Work for up to budgetMs. Returns true once done (or failed: see HasFailed).
	bool Step(int budgetMs)
	{
		if (m_bFailed)
			return true;

		int started = System.GetTickCount();
		while (m_iNextRow < m_iBlocksY)
		{
			DecodeRow(m_iNextRow);
			m_iNextRow++;
			if (System.GetTickCount() - started >= budgetMs)
				break;
		}

		return m_iNextRow >= m_iBlocksY;
	}

	//------------------------------------------------------------------------------------------------
	protected void DecodeRow(int by)
	{
		int width = m_Image.m_iWidth;
		int rowBase = WP_DdsHeader.HEADER_INTS + by * m_iBlocksX * 2;
		for (int bx = 0; bx < m_iBlocksX; bx++)
		{
			int colours = m_aInts[rowBase + bx * 2];
			int indices = m_aInts[rowBase + bx * 2 + 1];
			int c0 = colours & 0xFFFF;
			int c1 = (colours >> 16) & 0xFFFF;

			int r0 = ((c0 >> 11) & 31) * 255 / 31;
			int g0 = ((c0 >> 5) & 63) * 255 / 63;
			int b0 = (c0 & 31) * 255 / 31;
			int r1 = ((c1 >> 11) & 31) * 255 / 31;
			int g1 = ((c1 >> 5) & 63) * 255 / 63;
			int b1 = (c1 & 31) * 255 / 31;

			m_aPalette[0] = (r0 << 16) | (g0 << 8) | b0;
			m_aPalette[1] = (r1 << 16) | (g1 << 8) | b1;
			if (c0 > c1)
			{
				m_aPalette[2] = (((2 * r0 + r1) / 3) << 16) | (((2 * g0 + g1) / 3) << 8) | ((2 * b0 + b1) / 3);
				m_aPalette[3] = (((r0 + 2 * r1) / 3) << 16) | (((g0 + 2 * g1) / 3) << 8) | ((b0 + 2 * b1) / 3);
			}
			else
			{
				m_aPalette[2] = (((r0 + r1) / 2) << 16) | (((g0 + g1) / 2) << 8) | ((b0 + b1) / 2);
				m_aPalette[3] = 0;
			}

			for (int p = 0; p < 16; p++)
			{
				int px = bx * 4 + (p & 3);
				int py = by * 4 + p / 4;
				m_Image.m_aPixels[py * width + px] = m_aPalette[(indices >> (2 * p)) & 3];
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	bool HasFailed()
	{
		return m_bFailed;
	}

	//------------------------------------------------------------------------------------------------
	WP_Image GetImage()
	{
		return m_Image;
	}
}

//! Shrinks a WP_Image to a smaller size, a few rows per Step(). Each output pixel averages up to samples x samples
//! source pixels spread over its box (the same sampling as WP_ImageScaleJob, without the BMP).
class WP_ImageShrinkJob
{
	protected ref WP_Image m_Source;
	protected ref WP_Image m_Image;
	protected int m_iSamples;
	protected int m_iNextRow;
	protected ref array<int> m_aCols = {};
	protected ref array<int> m_aColCount = {};
	protected ref array<int> m_aRows = {};

	//------------------------------------------------------------------------------------------------
	void WP_ImageShrinkJob(notnull WP_Image source, int dstW, int dstH, int samples = 2)
	{
		m_Source = source;
		m_Image = new WP_Image(dstW, dstH);
		m_iSamples = Math.ClampInt(samples, 1, 8);

		m_aCols.Resize(dstW * m_iSamples);
		m_aColCount.Resize(dstW);
		for (int tx = 0; tx < dstW; tx++)
		{
			int start = (tx * source.m_iWidth) / dstW;
			int end = ((tx + 1) * source.m_iWidth) / dstW;
			m_aColCount[tx] = PickSamples(start, end, m_aCols, tx * m_iSamples);
		}

		m_aRows.Resize(m_iSamples);
	}

	//------------------------------------------------------------------------------------------------
	protected int PickSamples(int start, int end, notnull array<int> positions, int offset)
	{
		int span = end - start;
		if (span < 1)
			span = 1;

		int count = m_iSamples;
		if (span < count)
			count = span;

		for (int k = 0; k < count; k++)
		{
			positions[offset + k] = start + ((2 * k + 1) * span) / (2 * count);
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	bool Step(int budgetMs)
	{
		int started = System.GetTickCount();
		while (m_iNextRow < m_Image.m_iHeight)
		{
			ShrinkRow(m_iNextRow);
			m_iNextRow++;
			if (System.GetTickCount() - started >= budgetMs)
				break;
		}

		return m_iNextRow >= m_Image.m_iHeight;
	}

	//------------------------------------------------------------------------------------------------
	protected void ShrinkRow(int ty)
	{
		int srcW = m_Source.m_iWidth;
		int srcH = m_Source.m_iHeight;
		int dstW = m_Image.m_iWidth;
		int dstH = m_Image.m_iHeight;
		int rows = PickSamples((ty * srcH) / dstH, ((ty + 1) * srcH) / dstH, m_aRows, 0);

		for (int tx = 0; tx < dstW; tx++)
		{
			int r = 0;
			int g = 0;
			int b = 0;
			int first = tx * m_iSamples;
			int last = first + m_aColCount[tx];
			for (int ri = 0; ri < rows; ri++)
			{
				int srcRow = m_aRows[ri] * srcW;
				for (int si = first; si < last; si++)
				{
					int c = m_Source.m_aPixels[srcRow + m_aCols[si]];
					r += (c >> 16) & 255;
					g += (c >> 8) & 255;
					b += c & 255;
				}
			}

			int n = rows * m_aColCount[tx];
			m_Image.m_aPixels[ty * dstW + tx] = ((r / n) << 16) | ((g / n) << 8) | (b / n);
		}
	}

	//------------------------------------------------------------------------------------------------
	WP_Image GetImage()
	{
		return m_Image;
	}
}
