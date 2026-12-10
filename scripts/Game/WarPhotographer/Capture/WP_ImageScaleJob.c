// War Photographer: an RGB image in memory, and the time-sliced job that crops and shrinks a screenshot into one.
// Owned by: Capture.

//! Pixels as packed 0xRRGGBB ints, row-major, top row first.
class WP_Image
{
	int m_iWidth;
	int m_iHeight;
	ref array<int> m_aPixels = {};

	//------------------------------------------------------------------------------------------------
	void WP_Image(int width, int height)
	{
		m_iWidth = width;
		m_iHeight = height;
		m_aPixels.Resize(width * height);
	}
}

//! Crops a rectangle out of a BMP and box-filters it down to the target size, a few rows per Step() so the work
//! spreads over frames. Every source pixel inside the crop is read once.
class WP_ImageScaleJob
{
	protected ref WP_BmpReader m_Reader;
	protected ref WP_Image m_Image;
	protected int m_iSrcX;
	protected int m_iSrcY;
	protected int m_iSrcW;
	protected int m_iSrcH;
	protected int m_iNextRow;

	protected ref array<int> m_aColStart = {};
	protected ref array<int> m_aColEnd = {};
	protected ref array<int> m_aRow = {};
	protected ref array<int> m_aSumR = {};
	protected ref array<int> m_aSumG = {};
	protected ref array<int> m_aSumB = {};
	protected bool m_bFailed;

	//------------------------------------------------------------------------------------------------
	//! srcX/srcY/srcW/srcH: crop rectangle in the BMP, top-left origin. The reader must already be open.
	void WP_ImageScaleJob(notnull WP_BmpReader reader, int srcX, int srcY, int srcW, int srcH, int dstW, int dstH)
	{
		m_Reader = reader;
		m_iSrcX = srcX;
		m_iSrcY = srcY;
		m_iSrcW = srcW;
		m_iSrcH = srcH;
		m_Image = new WP_Image(dstW, dstH);

		m_aColStart.Resize(dstW);
		m_aColEnd.Resize(dstW);
		for (int tx = 0; tx < dstW; tx++)
		{
			int start = srcX + (tx * srcW) / dstW;
			int end = srcX + ((tx + 1) * srcW) / dstW;
			if (end <= start)
				end = start + 1;

			m_aColStart[tx] = start;
			m_aColEnd[tx] = end;
		}

		m_aSumR.Resize(dstW);
		m_aSumG.Resize(dstW);
		m_aSumB.Resize(dstW);
	}

	//------------------------------------------------------------------------------------------------
	//! Work for up to budgetMs. Returns true once the whole image is done (or failed: see HasFailed).
	bool Step(int budgetMs)
	{
		int started = System.GetTickCount();
		while (m_iNextRow < m_Image.m_iHeight)
		{
			if (!ScaleRow(m_iNextRow))
			{
				m_bFailed = true;
				return true;
			}

			m_iNextRow++;
			if (System.GetTickCount() - started >= budgetMs)
				break;
		}

		return m_iNextRow >= m_Image.m_iHeight;
	}

	//------------------------------------------------------------------------------------------------
	protected bool ScaleRow(int ty)
	{
		int dstW = m_Image.m_iWidth;
		int dstH = m_Image.m_iHeight;
		int rowStart = m_iSrcY + (ty * m_iSrcH) / dstH;
		int rowEnd = m_iSrcY + ((ty + 1) * m_iSrcH) / dstH;
		if (rowEnd <= rowStart)
			rowEnd = rowStart + 1;

		for (int clear = 0; clear < dstW; clear++)
		{
			m_aSumR[clear] = 0;
			m_aSumG[clear] = 0;
			m_aSumB[clear] = 0;
		}

		for (int sy = rowStart; sy < rowEnd; sy++)
		{
			if (!m_Reader.ReadRow(sy, m_aRow))
				return false;

			for (int tx = 0; tx < dstW; tx++)
			{
				int r = 0;
				int g = 0;
				int b = 0;
				int colEnd = m_aColEnd[tx];
				for (int sx = m_aColStart[tx]; sx < colEnd; sx++)
				{
					int c = m_aRow[sx];
					r += (c >> 16) & 255;
					g += (c >> 8) & 255;
					b += c & 255;
				}

				m_aSumR[tx] = m_aSumR[tx] + r;
				m_aSumG[tx] = m_aSumG[tx] + g;
				m_aSumB[tx] = m_aSumB[tx] + b;
			}
		}

		int rows = rowEnd - rowStart;
		int outBase = ty * dstW;
		for (int ox = 0; ox < dstW; ox++)
		{
			int n = rows * (m_aColEnd[ox] - m_aColStart[ox]);
			int outR = m_aSumR[ox] / n;
			int outG = m_aSumG[ox] / n;
			int outB = m_aSumB[ox] / n;
			m_Image.m_aPixels[outBase + ox] = (outR << 16) | (outG << 8) | outB;
		}

		return true;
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
