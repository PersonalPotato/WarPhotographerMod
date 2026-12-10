// War Photographer: logging helper so every module prints with the same prefix and can be silenced in one place.
// Owned by: Core.

class WP_Log
{
	static void Info(string msg)
	{
		Print(WP_Const.LOG_PREFIX + msg, LogLevel.NORMAL);
	}

	static void Debug(string msg)
	{
		if (WP_Settings.Get().m_bDebugLogging)
			Print(WP_Const.LOG_PREFIX + msg, LogLevel.DEBUG);
	}

	static void Warning(string msg)
	{
		Print(WP_Const.LOG_PREFIX + msg, LogLevel.WARNING);
	}

	static void Error(string msg)
	{
		Print(WP_Const.LOG_PREFIX + msg, LogLevel.ERROR);
	}
}
