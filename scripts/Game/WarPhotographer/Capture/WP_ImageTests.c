// War Photographer: checks for the image formats and the server's upload rules. Diag builds only; WP_SelfTest runs them.
// Owned by: Capture.
//
// BC1 write and read back, DDS header checks, wire sizes, retention day maths, WP_ImageStore's rules (only the
// asked player, only selects, header and checksum checks) with made-up records that never reach the gallery, and
// WP_ImageReceiver putting a pushed photo back together.

#ifdef ENABLE_DIAG
class WP_ImageTests
{
	protected static const int FAKE_ID_BASE = 770000;
	protected static const int OTHER_PLAYER = 990004;

	protected int m_iFailures;

	//------------------------------------------------------------------------------------------------
	//! Run every check as playerId (the local player, who stands in as the photographer). Returns the failures.
	static int Run(int playerId)
	{
		WP_ImageTests tests = new WP_ImageTests();
		array<int> ints = {};
		tests.TestRoundTrip(ints);
		tests.TestHeaderChecks(ints);
		tests.TestWireSize();
		tests.TestDays();
		if (!ints.IsEmpty())
		{
			tests.TestStore(playerId, ints);
			tests.TestReceiver(ints);
		}

		return tests.m_iFailures;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS images: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL images: " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A 16x8 gradient through the BC1 writer and back through the reader. Leaves the file's ints in ints.
	protected void TestRoundTrip(notnull array<int> ints)
	{
		WP_Image image = new WP_Image(16, 8);
		for (int y = 0; y < 8; y++)
		{
			for (int x = 0; x < 16; x++)
			{
				image.m_aPixels[y * 16 + x] = ((x * 16) << 16) | ((y * 32) << 8) | 128;
			}
		}

		FileIO.MakeDirectory("$profile:WarPhotographer");
		FileIO.MakeDirectory(WP_Settings.Get().m_sCaptureFolder);
		string path = WP_Settings.Get().m_sCaptureFolder + "/selftest_roundtrip.dds";
		WP_DdsWriteJob write = new WP_DdsWriteJob(image, path, WP_EDdsFormat.BC1);
		while (!write.Step(1000))
		{
		}

		Check(!write.HasFailed(), "write a 16x8 BC1 DDS");
		Check(WP_DdsHeader.ReadFile(path, ints), "read it back as ints");
		FileIO.DeleteFile(path);

		int width, height, totalInts;
		bool header = WP_DdsHeader.CheckBc1(ints, 1024, width, height, totalInts);
		Check(header && width == 16 && height == 8 && totalInts == ints.Count(), string.Format("header says 16x8 and the length matches (%1x%2, %3 of %4 ints)", width, height, ints.Count(), totalInts));
		if (!header)
		{
			ints.Clear();
			return;
		}

		WP_DdsReadJob read = new WP_DdsReadJob(ints, 1024);
		while (!read.Step(1000))
		{
		}

		Check(!read.HasFailed(), "decode the BC1 blocks");
		WP_Image back = read.GetImage();
		if (!back)
			return;

		int worst = 0;
		for (int i = 0; i < 128; i++)
		{
			int a = image.m_aPixels[i];
			int b = back.m_aPixels[i];
			int dr = Math.AbsInt(((a >> 16) & 255) - ((b >> 16) & 255));
			int dg = Math.AbsInt(((a >> 8) & 255) - ((b >> 8) & 255));
			int db = Math.AbsInt((a & 255) - (b & 255));
			if (dr > worst)
				worst = dr;
			if (dg > worst)
				worst = dg;
			if (db > worst)
				worst = db;
		}

		Check(worst <= 40, string.Format("decoded colours stay close to the original (worst channel error %1)", worst));

		WP_ImageShrinkJob shrink = new WP_ImageShrinkJob(back, 12, 8, 2);
		while (!shrink.Step(1000))
		{
		}

		Check(shrink.GetImage().m_iWidth == 12 && shrink.GetImage().m_iHeight == 8, "shrink a decoded image to 12x8");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestHeaderChecks(notnull array<int> ints)
	{
		if (ints.Count() < WP_DdsHeader.HEADER_INTS)
			return;

		int width, height, totalInts;
		array<int> bad = {};
		bad.Copy(ints);
		bad[0] = 0x12345678;
		Check(!WP_DdsHeader.CheckBc1(bad, 1024, width, height, totalInts), "a file without the DDS magic is refused");

		bad.Copy(ints);
		bad[4] = 4096;
		Check(!WP_DdsHeader.CheckBc1(bad, 1024, width, height, totalInts), "an image wider than the limit is refused");

		bad.Copy(ints);
		bad[21] = 0x35545844; // DXT5
		Check(!WP_DdsHeader.CheckBc1(bad, 1024, width, height, totalInts), "a DDS that isn't BC1 is refused");

		bad.Copy(ints);
		bad[3] = 10;
		Check(!WP_DdsHeader.CheckBc1(bad, 1024, width, height, totalInts), "a height that isn't a multiple of 4 is refused");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestWireSize()
	{
		int w, h;
		WP_ImageUploader.WireSize(960, 640, 720, w, h);
		Check(w == 720 && h == 480, string.Format("landscape wire copy is 720x480 (%1x%2)", w, h));
		WP_ImageUploader.WireSize(640, 960, 720, w, h);
		Check(w == 480 && h == 720, string.Format("portrait wire copy is 480x720 (%1x%2)", w, h));
		WP_ImageUploader.WireSize(960, 640, 2000, w, h);
		Check(w == 960 && h == 640, "a wire copy is never larger than the stored image");
		WP_ImageUploader.WireSize(960, 640, 240, w, h);
		Check(w == 240 && h == 160, string.Format("contact thumbnail size is 240x160 (%1x%2)", w, h));
	}

	//------------------------------------------------------------------------------------------------
	protected void TestDays()
	{
		Check(WP_ImageStore.DayNumber(2026, 12, 10) - WP_ImageStore.DayNumber(2026, 11, 30) == 10, "10 days from 30 Nov to 10 Dec");
		Check(WP_ImageStore.DayNumber(2027, 1, 1) - WP_ImageStore.DayNumber(2026, 12, 31) == 1, "1 day across new year");
		Check(WP_ImageStore.DayNumber(2028, 3, 1) - WP_ImageStore.DayNumber(2028, 2, 28) == 2, "leap day counted");
		int day = WP_ImageStore.DayFromName("$profile:WarPhotographer/images/20261201_120000_42.dds");
		Check(day == WP_ImageStore.DayNumber(2026, 12, 1), "kept image names give their session day");
		Check(WP_ImageStore.DayFromName("$profile:WarPhotographer/images/notes.dds") == 0, "other file names are left alone");
	}

	//------------------------------------------------------------------------------------------------
	protected WP_PhotoRecord MakeRecord(int photoId, int photographerId)
	{
		WP_PhotoRecord record = new WP_PhotoRecord();
		record.m_iPhotoId = photoId;
		record.m_iPhotographerId = photographerId;
		record.m_iClientShotId = 1;
		return record;
	}

	//------------------------------------------------------------------------------------------------
	//! Feed ints to the store as two parts (the first holds the header). checksumDelta spoils the checksum.
	protected void Upload(WP_ImageStore store, int senderId, int photoId, notnull array<int> ints, int checksumDelta = 0, int longSide = 0)
	{
		if (longSide <= 0)
			longSide = WP_Settings.Get().m_iWireImageLongSide;

		int checksum = WP_DdsHeader.Checksum(ints) + checksumDelta;
		int split = WP_DdsHeader.HEADER_INTS + 8;
		array<int> first = {};
		array<int> second = {};
		for (int i = 0; i < ints.Count(); i++)
		{
			if (i < split)
				first.Insert(ints[i]);
			else
				second.Insert(ints[i]);
		}

		store.HandleImagePart(senderId, photoId, longSide, 0, 2, ints.Count(), checksum, first);
		store.HandleImagePart(senderId, photoId, longSide, 1, 2, ints.Count(), checksum, second);
	}

	//------------------------------------------------------------------------------------------------
	protected void TestStore(int playerId, notnull array<int> ints)
	{
		WP_ImageStore store = WP_ImageStore.Get();
		if (!WP_Settings.Get().m_bPhotoImages)
		{
			Check(true, "store checks skipped: m_bPhotoImages is off");
			return;
		}

		// A pick asks the photographer; their upload is kept
		int okId = FAKE_ID_BASE + 1;
		WP_PhotoRecord okRecord = MakeRecord(okId, playerId);
		store.OnSelectChanged(okRecord, playerId, true);
		Upload(store, playerId, okId, ints);
		Check(store.HasImage(okId), "a picked photo's upload from its photographer is kept");
		array<int> kept = store.GetImage(okId);
		Check(kept && kept.Count() == ints.Count(), "the kept image is the whole file");

		// Someone else can't send it
		int strangerId = FAKE_ID_BASE + 2;
		store.OnSelectChanged(MakeRecord(strangerId, playerId), playerId, true);
		Upload(store, OTHER_PLAYER, strangerId, ints);
		Check(!store.HasImage(strangerId), "an upload from a player who wasn't asked is ignored");

		// A bad header is refused, and the photo isn't asked for any more
		array<int> bad = {};
		bad.Copy(ints);
		bad[0] = 0;
		Upload(store, playerId, strangerId, bad);
		Upload(store, playerId, strangerId, ints);
		Check(!store.HasImage(strangerId), "a bad header is refused and ends that upload");

		// A spoilt checksum is refused
		int checksumId = FAKE_ID_BASE + 3;
		store.OnSelectChanged(MakeRecord(checksumId, playerId), playerId, true);
		Upload(store, playerId, checksumId, ints, 1);
		Check(!store.HasImage(checksumId), "an upload whose checksum doesn't match is refused");

		// A dropped select cancels its upload
		int droppedId = FAKE_ID_BASE + 4;
		WP_PhotoRecord droppedRecord = MakeRecord(droppedId, playerId);
		store.OnSelectChanged(droppedRecord, playerId, true);
		store.OnSelectChanged(droppedRecord, playerId, false);
		Upload(store, playerId, droppedId, ints);
		Check(!store.HasImage(droppedId), "a dropped select's upload is cancelled");

		// No image taken for the shot: nothing is asked for
		int noShotId = FAKE_ID_BASE + 5;
		WP_PhotoRecord noShot = MakeRecord(noShotId, playerId);
		noShot.m_iClientShotId = 0;
		store.OnSelectChanged(noShot, playerId, true);
		Upload(store, playerId, noShotId, ints);
		Check(!store.HasImage(noShotId), "a photo with no image taken isn't asked for");

		for (int id = FAKE_ID_BASE + 1; id <= FAKE_ID_BASE + 5; id++)
		{
			store.Forget(id);
		}

		TestThumbs(store, playerId, ints);
	}

	//------------------------------------------------------------------------------------------------
	//! Contact thumbnails for a roll filed by someone else: asked for, relayed and dropped; too large is refused.
	protected void TestThumbs(WP_ImageStore store, int playerId, notnull array<int> ints)
	{
		WP_Settings settings = WP_Settings.Get();
		if (!settings.m_bRollThumbnails)
		{
			Check(true, "thumbnail checks skipped: m_bRollThumbnails is off");
			return;
		}

		int thumbSide = settings.m_iRollThumbLongSide;
		array<ref WP_PhotoRecord> records = {};
		int carriedId = FAKE_ID_BASE + 21;
		int tooBigId = FAKE_ID_BASE + 22;
		int ownId = FAKE_ID_BASE + 23;
		records.Insert(MakeRecord(carriedId, playerId));
		records.Insert(MakeRecord(tooBigId, playerId));
		store.OnPhotosFiled(records, OTHER_PLAYER);
		Check(store.IsThumbPending(carriedId), "filing a teammate's roll asks its photographer for thumbnails");

		Upload(store, playerId, carriedId, ints, 0, thumbSide);
		Check(!store.IsThumbPending(carriedId) && !store.HasImage(carriedId), "a thumbnail is relayed to the filer and not kept");

		array<int> big = {};
		big.Copy(ints);
		big[4] = thumbSide * 2;
		Upload(store, playerId, tooBigId, big, 0, thumbSide);
		Check(!store.IsThumbPending(tooBigId), "a thumbnail larger than asked for is refused");

		if (!WP_ImagePusher.PushToSelf())
		{
			array<ref WP_PhotoRecord> own = {};
			own.Insert(MakeRecord(ownId, playerId));
			store.OnPhotosFiled(own, playerId);
			Check(!store.IsThumbPending(ownId), "filing your own roll asks for no thumbnails");
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A front page photo arriving from the server in two parts is written and registered; a damaged one isn't.
	protected void TestReceiver(notnull array<int> ints)
	{
		WP_ImageReceiver receiver = WP_ImageReceiver.Get();
		int checksum = WP_DdsHeader.Checksum(ints);
		int split = WP_DdsHeader.HEADER_INTS + 8;
		array<int> first = {};
		array<int> second = {};
		for (int i = 0; i < ints.Count(); i++)
		{
			if (i < split)
				first.Insert(ints[i]);
			else
				second.Insert(ints[i]);
		}

		int goodId = FAKE_ID_BASE + 11;
		int fullSide = WP_Settings.Get().m_iWireImageLongSide;
		receiver.HandlePart(goodId, fullSide, 0, 2, ints.Count(), checksum, first);
		Check(!WP_PhotoThumbnail.HasImage(goodId), "a pushed photo isn't shown before its last part");
		receiver.HandlePart(goodId, fullSide, 1, 2, ints.Count(), checksum, second);
		Check(WP_PhotoThumbnail.HasImage(goodId), "a pushed photo is registered once its last part is in");
		string path = string.Format("%1/received/%2_%3.dds", WP_Settings.Get().m_sCaptureFolder, goodId, fullSide);
		Check(FileIO.FileExists(path), "the pushed photo is written to the received folder");

		int damagedId = FAKE_ID_BASE + 12;
		receiver.HandlePart(damagedId, fullSide, 0, 2, ints.Count(), checksum + 1, first);
		receiver.HandlePart(damagedId, fullSide, 1, 2, ints.Count(), checksum + 1, second);
		Check(!WP_PhotoThumbnail.HasImage(damagedId), "a pushed photo with a bad checksum isn't shown");

		int skippedId = FAKE_ID_BASE + 13;
		receiver.HandlePart(skippedId, fullSide, 1, 2, ints.Count(), checksum, second);
		Check(!WP_PhotoThumbnail.HasImage(skippedId), "parts that arrive without the first one are ignored");

		// A contact thumbnail first, then the front page copy replaces it; a thumbnail never replaces a larger copy
		int thumbSide = WP_Settings.Get().m_iRollThumbLongSide;
		int thumbId = FAKE_ID_BASE + 14;
		receiver.HandlePart(thumbId, thumbSide, 0, 2, ints.Count(), checksum, first);
		receiver.HandlePart(thumbId, thumbSide, 1, 2, ints.Count(), checksum, second);
		Check(receiver.GetRegisteredSide(thumbId) == thumbSide, "a relayed contact thumbnail is registered");
		receiver.HandlePart(thumbId, fullSide, 0, 2, ints.Count(), checksum, first);
		receiver.HandlePart(thumbId, fullSide, 1, 2, ints.Count(), checksum, second);
		Check(receiver.GetRegisteredSide(thumbId) == fullSide, "the front page copy replaces the thumbnail");
		receiver.HandlePart(thumbId, thumbSide, 0, 2, ints.Count(), checksum, first);
		receiver.HandlePart(thumbId, thumbSide, 1, 2, ints.Count(), checksum, second);
		Check(receiver.GetRegisteredSide(thumbId) == fullSide, "a thumbnail never replaces a larger copy");

		WP_PhotoThumbnail.Unregister(goodId);
		WP_PhotoThumbnail.Unregister(thumbId);
		FileIO.DeleteFile(path);
		FileIO.DeleteFile(string.Format("%1/received/%2_%3.dds", WP_Settings.Get().m_sCaptureFolder, thumbId, thumbSide));
		FileIO.DeleteFile(string.Format("%1/received/%2_%3.dds", WP_Settings.Get().m_sCaptureFolder, thumbId, fullSide));
	}
}
#endif
