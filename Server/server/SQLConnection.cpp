#include "stdafx.h"
#include "SQLConnection.h"
#include "sqlite3.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

using std::chrono::steady_clock;
using std::chrono::duration_cast;
using std::chrono::duration;

std::vector<SQLConnection*> vSQLConnection;
std::chrono::steady_clock::time_point startTime;

// Shared embedded SQLite state across all logical EDatabaseID connections
static sqlite3 * g_pSharedSQLiteDB = nullptr;
static std::string g_strSharedSQLitePath;
static std::recursive_mutex g_SQLiteMutex;

static std::string ToLowerAscii( const std::string & s )
{
	std::string out = s;
	for ( char & c : out )
		c = (char)std::tolower( (unsigned char)c );
	return out;
}

static bool FileExistsA( const std::string & path )
{
	if ( path.empty() )
		return false;
	DWORD attrs = GetFileAttributesA( path.c_str() );
	return ( attrs != INVALID_FILE_ATTRIBUTES ) && !( attrs & FILE_ATTRIBUTE_DIRECTORY );
}

static void EnsureParentDirExistsA( const std::string & path )
{
	for ( size_t i = 0; i < path.size(); ++i )
	{
		if ( path[i] == '\\' || path[i] == '/' )
		{
			std::string dir = path.substr( 0, i );
			if ( !dir.empty() && dir != "." && dir != ".." && !( dir.size() == 2 && dir[1] == ':' ) )
				CreateDirectoryA( dir.c_str(), nullptr );
		}
	}
}

static bool IsIdentChar( char c )
{
	return std::isalnum( (unsigned char)c ) || c == '_';
}

static void ReplaceAllCaseInsensitiveWord( std::string & text, const std::string & needle, const std::string & replacement, bool checkLeftBoundary, bool checkRightBoundary )
{
	if ( needle.empty() )
		return;
	std::string lowerText = ToLowerAscii( text );
	std::string lowerNeedle = ToLowerAscii( needle );
	size_t pos = 0;
	while ( ( pos = lowerText.find( lowerNeedle, pos ) ) != std::string::npos )
	{
		bool inQuote = false;
		for ( size_t q = 0; q < pos; ++q )
		{
			if ( text[q] == '\'' )
				inQuote = !inQuote;
		}
		bool leftOk = !checkLeftBoundary || pos == 0 || !IsIdentChar( text[pos - 1] );
		size_t endPos = pos + needle.size();
		bool rightOk = !checkRightBoundary || endPos >= text.size() || !IsIdentChar( text[endPos] );
		if ( !inQuote && leftOk && rightOk )
		{
			text.replace( pos, needle.size(), replacement );
			lowerText.replace( pos, lowerNeedle.size(), ToLowerAscii( replacement ) );
			pos += replacement.size();
		}
		else
		{
			pos += needle.size();
		}
	}
}

// Rewrites `SELECT [DISTINCT] TOP (N)` / `SELECT [DISTINCT] TOP N` into SQLite `LIMIT N`
// at the matching subquery closing parenthesis (or end of statement).
static std::string RewriteTopToLimit( const std::string & input )
{
	std::string out = input;
	for ( int iter = 0; iter < 16; ++iter )
	{
		std::string lower = ToLowerAscii( out );
		size_t foundTopStart = std::string::npos;
		size_t foundTopEnd = std::string::npos;
		std::string limitNum;

		bool inQuote = false;
		for ( size_t i = 0; i < lower.size(); ++i )
		{
			if ( out[i] == '\'' )
			{
				inQuote = !inQuote;
				continue;
			}
			if ( inQuote )
				continue;

			if ( lower.compare( i, 6, "select" ) == 0 &&
				( i == 0 || !IsIdentChar( lower[i - 1] ) ) &&
				( i + 6 < lower.size() && std::isspace( (unsigned char)lower[i + 6] ) ) )
			{
				size_t p = i + 6;
				while ( p < lower.size() && std::isspace( (unsigned char)lower[p] ) ) ++p;
				if ( lower.compare( p, 8, "distinct" ) == 0 && ( p + 8 < lower.size() && std::isspace( (unsigned char)lower[p + 8] ) ) )
				{
					p += 8;
					while ( p < lower.size() && std::isspace( (unsigned char)lower[p] ) ) ++p;
				}
				if ( lower.compare( p, 3, "top" ) == 0 &&
					( p + 3 < lower.size() && ( std::isspace( (unsigned char)lower[p + 3] ) || lower[p + 3] == '(' ) ) )
				{
					size_t ts = p;
					p += 3;
					while ( p < lower.size() && std::isspace( (unsigned char)lower[p] ) ) ++p;
					bool hasParen = false;
					if ( p < lower.size() && lower[p] == '(' )
					{
						hasParen = true;
						++p;
						while ( p < lower.size() && std::isspace( (unsigned char)lower[p] ) ) ++p;
					}
					size_t numStart = p;
					while ( p < lower.size() && std::isdigit( (unsigned char)lower[p] ) ) ++p;
					if ( p > numStart )
					{
						std::string num = out.substr( numStart, p - numStart );
						if ( hasParen )
						{
							while ( p < lower.size() && std::isspace( (unsigned char)lower[p] ) ) ++p;
							if ( p < lower.size() && lower[p] == ')' )
								++p;
							else
								continue;
						}
						while ( p < lower.size() && std::isspace( (unsigned char)lower[p] ) ) ++p;
						foundTopStart = ts;
						foundTopEnd = p;
						limitNum = num;
						break;
					}
				}
			}
		}

		if ( foundTopStart == std::string::npos )
			break;

		// Locate end of this SELECT scope (matching ')' or ';' or end of string)
		int depth = 0;
		bool q = false;
		size_t insertPos = out.size();
		for ( size_t k = foundTopEnd; k < out.size(); ++k )
		{
			if ( out[k] == '\'' )
			{
				q = !q;
				continue;
			}
			if ( q )
				continue;
			if ( out[k] == '(' )
				++depth;
			else if ( out[k] == ')' )
			{
				if ( depth == 0 )
				{
					insertPos = k;
					break;
				}
				--depth;
			}
			else if ( out[k] == ';' && depth == 0 )
			{
				insertPos = k;
				break;
			}
		}

		std::string limitClause = " LIMIT " + limitNum + " ";
		out.insert( insertPos, limitClause );
		out.erase( foundTopStart, foundTopEnd - foundTopStart );
	}
	return out;
}

// Rewrites `INSERT INTO ... OUTPUT INSERTED.<col> VALUES (...)` to `INSERT INTO ... VALUES (...) RETURNING <col>`
static std::string RewriteOutputInsertedToReturning( const std::string & input )
{
	std::string lower = ToLowerAscii( input );
	size_t pos = lower.find( "output inserted." );
	if ( pos == std::string::npos )
	{
		pos = lower.find( "output inserted ." );
		if ( pos == std::string::npos )
			return input;
	}
	size_t dotPos = input.find( '.', pos );
	if ( dotPos == std::string::npos )
		return input;
	size_t colStart = dotPos + 1;
	while ( colStart < input.size() && std::isspace( (unsigned char)input[colStart] ) ) ++colStart;
	size_t colEnd = colStart;
	while ( colEnd < input.size() && ( IsIdentChar( input[colEnd] ) || input[colEnd] == '[' || input[colEnd] == ']' ) ) ++colEnd;
	if ( colEnd == colStart )
		return input;
	std::string colName = input.substr( colStart, colEnd - colStart );
	size_t eraseEnd = colEnd;
	while ( eraseEnd < input.size() && std::isspace( (unsigned char)input[eraseEnd] ) ) ++eraseEnd;

	std::string out = input;
	out.erase( pos, eraseEnd - pos );
	while ( !out.empty() && ( std::isspace( (unsigned char)out.back() ) || out.back() == ';' ) )
		out.pop_back();
	out += " RETURNING " + colName;
	return out;
}

static std::string TranslateToSQLite( const char * pszQuery )
{
	if ( !pszQuery )
		return "";
	std::string q( pszQuery );

	// Strip cross-database qualifiers (all 10 DBs live in single priston.db)
	static const char * kDbNames[] = {
		"GameDB", "ItemDB", "SkillDB", "SkillDBNew", "EventDB",
		"ServerDB", "ClanDB", "ChatDB", "UserDB", "LogDB"
	};
	for ( const char * dbName : kDbNames )
	{
		std::string bracketed = std::string( "[" ) + dbName + "].";
		std::string bare = std::string( dbName ) + ".";
		ReplaceAllCaseInsensitiveWord( q, bracketed.c_str(), "", false, false );
		ReplaceAllCaseInsensitiveWord( q, bare.c_str(), "", true, false );
	}
	ReplaceAllCaseInsensitiveWord( q, "SQL_Latin1_General_CP1_CI_AS", "NOCASE", true, true );

	// Strip dbo schema qualifiers and NOLOCK hints
	ReplaceAllCaseInsensitiveWord( q, "[dbo].", "", false, false );
	ReplaceAllCaseInsensitiveWord( q, "dbo.", "", true, false );
	ReplaceAllCaseInsensitiveWord( q, "WITH (NOLOCK)", "", true, true );
	ReplaceAllCaseInsensitiveWord( q, "WITH(NOLOCK)", "", true, true );

	// Date & utility functions used by PristonTale-EU
	ReplaceAllCaseInsensitiveWord( q, "DATEADD(day,-7,GETDATE())", "datetime('now','localtime','-7 days')", true, false );
	ReplaceAllCaseInsensitiveWord( q, "DATEADD(day, -7, GETDATE())", "datetime('now','localtime','-7 days')", true, false );
	ReplaceAllCaseInsensitiveWord( q, "DATEADD(hour, ?, GETDATE())", "datetime('now','localtime', printf('%+d hours', ?))", true, false );
	ReplaceAllCaseInsensitiveWord( q, "DATEADD(hour,?,GETDATE())", "datetime('now','localtime', printf('%+d hours', ?))", true, false );
	ReplaceAllCaseInsensitiveWord( q, "GETDATE()", "datetime('now','localtime')", true, false );
	ReplaceAllCaseInsensitiveWord( q, "GETUTCDATE()", "datetime('now')", true, false );
	ReplaceAllCaseInsensitiveWord( q, "NEWID()", "RANDOM()", true, false );
	ReplaceAllCaseInsensitiveWord( q, "ISNULL(", "IFNULL(", true, false );
	ReplaceAllCaseInsensitiveWord( q, "LEN(", "LENGTH(", true, false );

	// Handle OUTPUT INSERTED.<col> -> RETURNING <col>
	q = RewriteOutputInsertedToReturning( q );

	// Handle SELECT [DISTINCT] TOP (N) -> LIMIT N
	q = RewriteTopToLimit( q );

	return q;
}

static bool ParseSQLiteDateTimeToSystemTime( const char * pszText, SYSTEMTIME * psOut )
{
	if ( !psOut )
		return false;
	ZeroMemory( psOut, sizeof( SYSTEMTIME ) );
	if ( !pszText || !pszText[0] )
		return true;

	int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, ms = 0;
	int matched = sscanf_s( pszText, "%d-%d-%d %d:%d:%d.%d", &y, &mo, &d, &h, &mi, &s, &ms );
	if ( matched < 3 )
		matched = sscanf_s( pszText, "%d-%d-%dT%d:%d:%d.%d", &y, &mo, &d, &h, &mi, &s, &ms );
	if ( matched >= 3 && y > 0 && mo >= 1 && mo <= 12 && d >= 1 && d <= 31 )
	{
		psOut->wYear = (WORD)y;
		psOut->wMonth = (WORD)mo;
		psOut->wDay = (WORD)d;
		psOut->wHour = (WORD)h;
		psOut->wMinute = (WORD)mi;
		psOut->wSecond = (WORD)s;
		psOut->wMilliseconds = (WORD)( ms > 999 ? ms / 1000 : ms );
		return true;
	}
	return false;
}

static sqlite3 * OpenSharedSQLite( const std::string & path )
{
	std::lock_guard<std::recursive_mutex> lock( g_SQLiteMutex );
	if ( g_pSharedSQLiteDB )
		return g_pSharedSQLiteDB;

	EnsureParentDirExistsA( path );
	sqlite3 * db = nullptr;
	int rc = sqlite3_open_v2(
		path.c_str(),
		&db,
		SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
		nullptr
	);
	if ( rc != SQLITE_OK || !db )
	{
		LOGERROR( "[SQLite] Error opening '%s': %s", path.c_str(), db ? sqlite3_errmsg( db ) : "out of memory" );
		if ( db )
			sqlite3_close( db );
		return nullptr;
	}

	sqlite3_busy_timeout( db, 10000 );
	sqlite3_exec( db, "PRAGMA journal_mode = WAL;", nullptr, nullptr, nullptr );
	sqlite3_exec( db, "PRAGMA synchronous = NORMAL;", nullptr, nullptr, nullptr );
	sqlite3_exec( db, "PRAGMA foreign_keys = OFF;", nullptr, nullptr, nullptr );
	sqlite3_exec( db, "PRAGMA temp_store = MEMORY;", nullptr, nullptr, nullptr );

	g_pSharedSQLiteDB = db;
	g_strSharedSQLitePath = path;
	STATUS( "[SQLite] Connected to embedded database: %s", path.c_str() );
	return g_pSharedSQLiteDB;
}

BOOL show_errorSQL( unsigned int handletype, const SQLHANDLE& handle )
{
	static SQLCHAR sqlstateSqlError[ 1024 ];
	static SQLCHAR messageSqlError[ 1024 ];
	static char szBufSQLError[ 2048 ];
	ZeroMemory( szBufSQLError, 2048 );
	ZeroMemory( sqlstateSqlError, 1024 );
	ZeroMemory( messageSqlError, 1024 );

	if ( SQL_SUCCESS == SQLGetDiagRecA( handletype, handle, 1, sqlstateSqlError, NULL, messageSqlError, 1024, NULL ) )
	{
		STRINGFORMAT( szBufSQLError, "Message: %s\nSQLSTATE: %s\n", messageSqlError, sqlstateSqlError );
		LOGERROR( szBufSQLError );
		return TRUE;
	}
	return FALSE;
}

DatabaseStructureData saDatabaseData[]
{
	{ DATABASEID_GameDB,				 "GameDB" },
	{ DATABASEID_GameDB_Event,			 "GameDB" },
	{ DATABASEID_GameDB_Aging,			 "GameDB" },
	{ DATABASEID_GameDB_Npc,			 "GameDB" },
	{ DATABASEID_GameDB_Monsters,		 "GameDB" },
	{ DATABASEID_GameDB_Mixing,			 "GameDB" },
	{ DATABASEID_GameDB_QuestList,		 "GameDB" },
	{ DATABASEID_GameDB_QuestList_Top,	 "GameDB" },
	{ DATABASEID_GameDB_QuestEventList,	 "GameDB" },
	{ DATABASEID_GameDB_PetSystem,		 "GameDB" },
	{ DATABASEID_GameDB_PetSystem_Skin,	 "GameDB" },
	{ DATABASEID_ServerDB,			"ServerDB" },
	{ DATABASEID_LogDB,				"LogDB" },
	{ DATABASEID_LogDB_ServerLog,	"LogDB" },
	{ DATABASEID_LogDB_Cleaner,		"LogDB" },
	{ DATABASEID_LogDB_PacketLog,	"LogDB" },
	{ DATABASEID_LogDB_DatabaseLog,	"LogDB" },
	{ DATABASEID_LogDB_EventKill,	"LogDB" },
	{ DATABASEID_SkillDB,			"SkillDB" },
	{ DATABASEID_SkillDBNew,        "SkillDBNew" },
	{ DATABASEID_EventDB,			"EventDB" },
	{ DATABASEID_ItemDB,			"ItemDB" },
	{ DATABASEID_ClanDB,			"ClanDB" },
	{ DATABASEID_ClanDB_2,			"ClanDB" },
	{ DATABASEID_ClanDB_3,			"ClanDB" },
	{ DATABASEID_ClanDB_4,			"ClanDB" },
	{ DATABASEID_ChatDB,			"ChatDB" },
	{ DATABASEID_ChatDB_Cleaner,	"ChatDB" },

	{ DATABASEID_UserDB_LocalServer_Misc,		 "UserDB" },
	{ DATABASEID_UserDB_LocalServer_UserInfo,	 "UserDB" },
	{ DATABASEID_UserDB_LocalServer_CharInfo,	 "UserDB" },
	{ DATABASEID_UserDB_LocalServer_Bless,		 "UserDB" },
	{ DATABASEID_UserDB_LocalServer_Quest,		 "UserDB" },
	{ DATABASEID_UserDB_LocalServer_Quest_Sub,	 "UserDB" },
	{ DATABASEID_UserDB_LocalServer_Timers,		 "UserDB" },
	{ DATABASEID_UserDB_LocalServer_TitleAura,	 "UserDB" },
	{ DATABASEID_UserDB_LocalServer_KillTracker, "UserDB" },
	{ DATABASEID_UserDB_LocalServer_ItemBox,	 "UserDB" },

	{ DATABASEID_UserDB_PrimaryServer,			"UserDB" },
	{ DATABASEID_UserDB_PrimaryServer_2,		"UserDB" },
	{ DATABASEID_UserDB_PrimaryServerSyncer,	"UserDB" },
};

SQLConnection::SQLConnection()
{
	ZeroMemory( baBlock, sizeof( baBlock ) );
	ZeroMemory( iaBlock, sizeof( iaBlock ) );
}

SQLConnection::~SQLConnection()
{
	if ( pSQLiteStmt )
	{
		sqlite3_finalize( (sqlite3_stmt*)pSQLiteStmt );
		pSQLiteStmt = nullptr;
	}
}

void SQLConnection::LogDatabaseStats()
{
	SQLConnection * pcDB = SQLCONNECTION ( DATABASEID_LogDB_DatabaseLog );
	if ( pcDB->Open () )
	{
		const char * szQueryLocal = "INSERT INTO DatabaseLog ([ServerType],[DatabaseID],[SubID],[TotalCount],[TotalDurationMS],[MinDurationMS],[MaxDurationMS],[DateTime]) VALUES (?,?,?,?,?,?,?,GETDATE())";

		DWORD iOpenID = 0;
		DatabaseStat * pStat = NULL;

		for ( auto & kv : sDBStat )
		{
			iOpenID = kv.first;
			pStat = &kv.second;

			if ( pcDB->Prepare( szQueryLocal ) )
			{
				pcDB->BindParameterInput( 1, EDatabaseDataType::PARAMTYPE_Integer, &GAME_SERVER );
				pcDB->BindParameterInput( 2, EDatabaseDataType::PARAMTYPE_Integer, &eID );
				pcDB->BindParameterInput( 3, EDatabaseDataType::PARAMTYPE_Integer, &iOpenID );
				pcDB->BindParameterInput( 4, EDatabaseDataType::PARAMTYPE_Integer, &pStat->iCounter );
				pcDB->BindParameterInput( 5, EDatabaseDataType::PARAMTYPE_Float, &pStat->fTotalDuration );
				pcDB->BindParameterInput( 6, EDatabaseDataType::PARAMTYPE_Float, &pStat->fMinDuration );
				pcDB->BindParameterInput( 7, EDatabaseDataType::PARAMTYPE_Float, &pStat->fMaxDuration );
				pcDB->Execute();
			}
			pcDB->Clear();
		}

		pcDB->Close ();
		pStat = NULL;
	}
}

DatabaseStructureData * SQLConnection::GetDatabaseData( EDatabaseID eDatabaseID )
{
	for ( auto & v : saDatabaseData )
	{
		if ( v.eDatabaseID == eDatabaseID )
			return &v;
	}
	return NULL;
}

SQLINTEGER * SQLConnection::BlockNext()
{
	for ( int i = 0; i < MAX_PARAMS; i++ )
	{
		if ( baBlock[i] == false )
		{
			baBlock[i] = true;
			return &iaBlock[i];
		}
	}
	return NULL;
}

void SQLConnection::BlockFree()
{
	for ( int i = 0; i < MAX_PARAMS; i++ )
		baBlock[i] = false;
}

void SQLConnection::Init( EDatabaseID eDatabaseID, std::string configPrefix )
{
	strcpy_s( szDatabaseName, GetDatabaseData( eDatabaseID )->pszDatabaseName );
	eID = eDatabaseID;

	std::string strEngine;
	std::string strSQLitePath;
	std::string szHost;
	std::string szUser;
	std::string szPasswrd;
	std::string strDriver;

	INI::CReader * pcReader = new INI::CReader( "server.ini" );
	if ( pcReader )
	{
		strEngine = pcReader->ReadString( "Database", "Engine" );
		strSQLitePath = pcReader->ReadString( "Database", "SQLitePath" );

		if ( !configPrefix.empty() )
		{
			szHost = pcReader->ReadString( "Database", FormatString( "%s_%s", configPrefix.c_str(), "Host" ) );
			szUser = pcReader->ReadString( "Database", FormatString( "%s_%s", configPrefix.c_str(), "User" ) );
			szPasswrd = pcReader->ReadString( "Database", FormatString( "%s_%s", configPrefix.c_str(), "Password" ) );
		}
		if ( szHost.empty() )
			szHost = pcReader->ReadString( "Database", "Host" );
		if ( szUser.empty() )
			szUser = pcReader->ReadString( "Database", "User" );
		if ( szPasswrd.empty() )
			szPasswrd = pcReader->ReadString( "Database", "Password" );
		strDriver = pcReader->ReadString( "Database", "Driver" );
	}
	SAFE_DELETE( pcReader );

	std::string lowerEngine = ToLowerAscii( strEngine );
	std::string resolvedSQLitePath = strSQLitePath;
	if ( resolvedSQLitePath.empty() )
	{
		if ( FileExistsA( "..\\data\\priston.db" ) )
			resolvedSQLitePath = "..\\data\\priston.db";
		else if ( FileExistsA( "data\\priston.db" ) )
			resolvedSQLitePath = "data\\priston.db";
		else if ( FileExistsA( "priston.db" ) )
			resolvedSQLitePath = "priston.db";
		else
			resolvedSQLitePath = "..\\data\\priston.db";
	}

	// Auto-select SQLite when Engine=SQLite, or when Engine is unset and priston.db exists
	bool wantSQLite = ( lowerEngine == "sqlite" ) || ( lowerEngine.empty() && FileExistsA( resolvedSQLitePath ) );

	InitializeCriticalSection( &sCriticalSection );
	BlockFree();

	if ( wantSQLite )
	{
		bUseSQLite = true;
		pSQLiteDB = OpenSharedSQLite( resolvedSQLitePath );
		vSQLConnection.push_back( this );
		return;
	}

	// Legacy ODBC / SQL Server mode (Engine=MSSQL or default when no priston.db is present)
	bUseSQLite = false;

	if ( SQL_SUCCESS != SQLAllocHandle( SQL_HANDLE_ENV, SQL_NULL_HANDLE, &hEnv ) )
		show_errorSQL( SQL_HANDLE_ENV, hStatement );

	if ( SQL_SUCCESS != SQLSetEnvAttr( hEnv, SQL_ATTR_ODBC_VERSION, ( SQLPOINTER )SQL_OV_ODBC3, 0 ) )
		return;

	if ( SQL_SUCCESS != SQLAllocHandle( SQL_HANDLE_DBC, hEnv, &hConnection ) )
		show_errorSQL( SQL_HANDLE_DBC, hStatement );

	SQLSetConnectAttrA( hConnection, SQL_LOGIN_TIMEOUT, ( SQLPOINTER )5, SQL_IS_INTEGER );

	char szStringConnectionSQL[ 512 ];
	SQLCHAR strconn[ 512 ];
	ZeroMemory( szStringConnectionSQL, 512 );

	STRINGFORMAT( szStringConnectionSQL, "Persist Security Info=False; Integrated Security=False; Driver=%s; Server=%s; Database=%s; Uid=%s; Pwd=%s;",
		strDriver.c_str(), szHost.c_str(), szDatabaseName, szUser.c_str(), szPasswrd.c_str() );

	memcpy( strconn, szStringConnectionSQL, 512 );
	SQLCHAR retconstring[ 1024 ];

	SQLDriverConnectA( hConnection, NULL, strconn, lstrlenA((char*)strconn), retconstring, 1024, NULL, SQL_DRIVER_NOPROMPT );

	if ( SQL_SUCCESS != SQLAllocHandle( SQL_HANDLE_STMT, hConnection, &hStatement ) )
		show_errorSQL( SQL_HANDLE_DBC, hStatement );

	SQLSetStmtAttr( hStatement, SQL_ATTR_CURSOR_SCROLLABLE, (SQLPOINTER)SQL_SCROLLABLE, SQL_IS_INTEGER );

	vSQLConnection.push_back( this );
}

BOOL SQLConnection::SQLTimeStampToSystemTime( SYSTEMTIME * psSystemTime, SQL_TIMESTAMP_STRUCT * psSQLTimeStamp )
{
	if ( !psSystemTime || !psSQLTimeStamp )
		return FALSE;

	psSystemTime->wYear			= psSQLTimeStamp->year;
	psSystemTime->wMonth		= psSQLTimeStamp->month;
	psSystemTime->wDayOfWeek	= 0;
	psSystemTime->wDay			= psSQLTimeStamp->day;
	psSystemTime->wHour			= psSQLTimeStamp->hour;
	psSystemTime->wMinute		= psSQLTimeStamp->minute;
	psSystemTime->wSecond		= psSQLTimeStamp->second;
	psSystemTime->wMilliseconds = (WORD)psSQLTimeStamp->fraction;

	return TRUE;
}

void SQLConnection::SetUniqueSubID( int iUniqueSubID )
{
	this->iLastUniqueSubID = this->iUniqueSubID;
	this->iUniqueSubID = iUniqueSubID;
}

BOOL SQLConnection::Open( )
{
	EnterCriticalSection( &sCriticalSection );

#ifdef MEASURE_SQL_EXECUTION_TIME
	startTime = high_resolution_clock::now();
	if ( uNextDBLogTime == 0 )
	{
#ifdef DEBUG
		uNextDBLogTime = TIME + 10;
#else
		uNextDBLogTime = TIME + 600;
#endif
	}
#endif

	if ( bOpen )
	{
		LOGERROR( "[DB %s : %d : %d][Open()] : A previous connection was not closed! (Connection was last opened by sub id: %d)", szDatabaseName, eID, iUniqueSubID, this->iLastUniqueSubID );
	}

	bOpen = TRUE;
	return TRUE;
}

BOOL SQLConnection::Prepare( const char * pszQuery, bool p_IgnoreUnsecure )
{
	if ( !bOpen )
	{
		LOGERROR( "[DB %s : %d : %d][Prepare()] : %s [%s]", szDatabaseName, eID, iUniqueSubID, pszQuery, bOpen ? "TRUE" : "FALSE" );
		return FALSE;
	}

	strcpy_s( szQuery, pszQuery );

	// SQLI guard on original query (before SQLite translation adds its own single-quoted literals)
	for ( int i = 0; i < _countof( szQuery ); i++ )
	{
		if ( szQuery[i] == 0 )
			break;
		if ( !p_IgnoreUnsecure && szQuery[i] == 0x27 )
		{
			WARN("[DB %s : %d : %d] [Prepare()] : Query not secure! %s", szDatabaseName, eID, iUniqueSubID, szQuery);
			return FALSE;
		}
	}

	if ( bUseSQLite )
	{
		if ( !pSQLiteDB )
			return FALSE;

		if ( pSQLiteStmt )
		{
			sqlite3_finalize( (sqlite3_stmt*)pSQLiteStmt );
			pSQLiteStmt = nullptr;
		}
		bSQLiteReadyToFetch = false;
		iSQLiteLastChanges = 0;

		strSQLiteQuery = TranslateToSQLite( szQuery );

		std::lock_guard<std::recursive_mutex> lock( g_SQLiteMutex );
		sqlite3_stmt * stmt = nullptr;
		int rc = sqlite3_prepare_v2( (sqlite3*)pSQLiteDB, strSQLiteQuery.c_str(), -1, &stmt, nullptr );
		if ( rc != SQLITE_OK || !stmt )
		{
			LOGERROR( "[SQLite %s : %d : %d][Prepare()] Error: %s | Query: %s", szDatabaseName, eID, iUniqueSubID, sqlite3_errmsg( (sqlite3*)pSQLiteDB ), strSQLiteQuery.c_str() );
			return FALSE;
		}
		pSQLiteStmt = stmt;
		bPrepared = TRUE;
		return TRUE;
	}

	if ( SQLPrepareA( hStatement, (SQLCHAR*)szQuery, SQL_NTS ) == SQL_ERROR )
	{
		LOGERROR( "[DB %s : %d : %d][Prepare()] Error : %s", szDatabaseName, eID, iUniqueSubID, szQuery );
		show_errorSQL( SQL_HANDLE_STMT, hStatement );
		return FALSE;
	}

	bPrepared = TRUE;
	return TRUE;
}

BOOL SQLConnection::ExecuteUpdate()
{
	if ( !bOpen || !bPrepared )
	{
		LOGERROR( "[DB %s : %d : %d][ExecuteUpdate()] : %s [%s,%s]", szDatabaseName, eID, iUniqueSubID, szQuery, bOpen ? "TRUE" : "FALSE", bPrepared ? "TRUE" : "FALSE" );
		return FALSE;
	}

	if ( bUseSQLite )
	{
		if ( !Execute( false ) )
			return FALSE;
		if ( iSQLiteLastChanges <= 0 )
		{
			WARN( "[SQLite %s : %d : %d][ExecuteUpdate()] No row was updated : %s", szDatabaseName, eID, iUniqueSubID, strSQLiteQuery.c_str() );
			return FALSE;
		}
		return TRUE;
	}

	SQLRETURN iRetCode = SQL_SUCCESS;
	SQLINTEGER row_count;

	if ( ( iRetCode = SQLExecute( hStatement ) ) == SQL_ERROR )
	{
		LOGERROR( "[DB %s : %d : %d][ExecuteUpdate()] Error : %s", szDatabaseName, eID, iUniqueSubID, szQuery );
		show_errorSQL( SQL_HANDLE_STMT, hStatement );
		return FALSE;
	}
	else
	{
		if ( SQLRowCount( hStatement, &row_count ) == SQL_ERROR )
		{
			LOGERROR( "[DB %s : %d : %d][ExecuteUpdate()] SQLRowCount Error : %s", szDatabaseName, eID, iUniqueSubID, szQuery );
			show_errorSQL( SQL_HANDLE_STMT, hStatement );
			return FALSE;
		}
		else if ( row_count <= 0 )
		{
			WARN( "[DB %s : %d : %d][ExecuteUpdate()] No row was updated : %s", szDatabaseName, eID, iUniqueSubID, szQuery );
			show_errorSQL( SQL_HANDLE_STMT, hStatement );
			return FALSE;
		}
	}

	return TRUE;
}

BOOL SQLConnection::Execute( bool bSupressError )
{
	if ( !bOpen || !bPrepared )
	{
		LOGERROR( "[DB %s : %d : %d][Execute()] : %s [%s,%s]", szDatabaseName, eID, iUniqueSubID, szQuery, bOpen ? "TRUE" : "FALSE", bPrepared ? "TRUE" : "FALSE" );
		return FALSE;
	}

	if ( bUseSQLite )
	{
		if ( !pSQLiteDB || !pSQLiteStmt )
			return FALSE;

		sqlite3_stmt * stmt = (sqlite3_stmt*)pSQLiteStmt;
		int colCount = sqlite3_column_count( stmt );
		if ( colCount > 0 )
		{
			// SELECT, PRAGMA, or INSERT ... RETURNING — stepped lazily by Fetch()
			bSQLiteReadyToFetch = true;
			iSQLiteLastChanges = 0;
			return TRUE;
		}

		// Pure DML/DDL without result set — execute immediately
		std::lock_guard<std::recursive_mutex> lock( g_SQLiteMutex );
		int rc = sqlite3_step( stmt );
		if ( rc != SQLITE_DONE && rc != SQLITE_ROW )
		{
			if ( !bSupressError )
				LOGERROR( "[SQLite %s : %d : %d][Execute()] Error: %s | Query: %s", szDatabaseName, eID, iUniqueSubID, sqlite3_errmsg( (sqlite3*)pSQLiteDB ), strSQLiteQuery.c_str() );
			return FALSE;
		}
		iSQLiteLastChanges = sqlite3_changes( (sqlite3*)pSQLiteDB );
		bSQLiteReadyToFetch = false;
		return TRUE;
	}

	SQLRETURN iRetCode = SQL_SUCCESS;
	if ( ( iRetCode = SQLExecute( hStatement ) ) == SQL_ERROR )
	{
		if ( !bSupressError )
		{
			LOGERROR( "[DB %s : %d : %d ][Execute()] Error : %s", szDatabaseName, eID, iUniqueSubID, szQuery );
			show_errorSQL( SQL_HANDLE_STMT, hStatement );
		}
		return FALSE;
	}
	return TRUE;
}

BOOL SQLConnection::Execute( const char * pszQuery )
{
	if ( !bOpen )
	{
		LOGERROR( "[DB %s : %d : %d][Execute()] : %s [%s,%s]", szDatabaseName, eID, iUniqueSubID, pszQuery, bOpen ? "TRUE" : "FALSE", bPrepared ? "TRUE" : "FALSE" );
		return FALSE;
	}

	if ( bUseSQLite )
	{
		if ( !pSQLiteDB || !pszQuery )
			return FALSE;

		std::string lower = ToLowerAscii( pszQuery );
		std::lock_guard<std::recursive_mutex> lock( g_SQLiteMutex );

		// Handle legacy SQL Server stored procedures natively in SQLite
		if ( lower.find( "cleanupoldlogs" ) != std::string::npos )
		{
			static const char * kLogTables[] = {
				"AccountLog", "CharacterLog", "CheatLog", "CoinLog",
				"DatabaseLog", "EventKillLog", "EventLog", "GoldLog",
				"ItemCreateLog", "ItemLog", "PacketLog", "ServerLog", "WarehouseLog"
			};
			for ( const char * tbl : kLogTables )
			{
				std::string sql = std::string( "DELETE FROM \"" ) + tbl + "\" WHERE DateTime < datetime('now','localtime','-30 days');";
				sqlite3_exec( (sqlite3*)pSQLiteDB, sql.c_str(), nullptr, nullptr, nullptr );
			}
			return TRUE;
		}
		if ( lower.find( "cleanupoldchatlogs" ) != std::string::npos )
		{
			static const char * kChatTables[] = {
				"PublicChat", "PrivateChat", "PartyChat", "ClanChat", "TradeChat"
			};
			for ( const char * tbl : kChatTables )
			{
				std::string sql = std::string( "DELETE FROM \"" ) + tbl + "\" WHERE DateTime < datetime('now','localtime','-30 days');";
				sqlite3_exec( (sqlite3*)pSQLiteDB, sql.c_str(), nullptr, nullptr, nullptr );
			}
			return TRUE;
		}
		if ( lower.find( "givewantedmoriphtitlesbasedonkills" ) != std::string::npos ||
			 lower.find( "givewantedwolftitlesbasedonkills" ) != std::string::npos )
		{
			return TRUE;
		}

		std::string sql = TranslateToSQLite( pszQuery );
		char * errMsg = nullptr;
		int rc = sqlite3_exec( (sqlite3*)pSQLiteDB, sql.c_str(), nullptr, nullptr, &errMsg );
		if ( rc != SQLITE_OK )
		{
			LOGERROR( "[SQLite %s : %d : %d][Execute()] Error: %s | Query: %s", szDatabaseName, eID, iUniqueSubID, errMsg ? errMsg : sqlite3_errmsg( (sqlite3*)pSQLiteDB ), sql.c_str() );
			if ( errMsg )
				sqlite3_free( errMsg );
			return FALSE;
		}
		return TRUE;
	}

	SQLRETURN iRetCode = SQL_SUCCESS;
	if ( ( iRetCode = SQLExecDirectA( hStatement, (SQLCHAR*)pszQuery, SQL_NTS ) ) == SQL_ERROR )
	{
		LOGERROR( "[DB %s : %d : %d][Execute()] Error : %s", szDatabaseName, eID, iUniqueSubID, pszQuery );
		show_errorSQL( SQL_HANDLE_STMT, hStatement );
		return FALSE;
	}
	return TRUE;
}

BOOL SQLConnection::BindParameterInput( int iPosition, EDatabaseDataType eDataType, void * pParameter, int iSize )
{
	if ( !bOpen || !bPrepared )
	{
		LOGERROR( "[DB %s : %d : %d][BindParameterInput()] : %s [%s,%s]", szDatabaseName, eID, iUniqueSubID, szQuery, bOpen ? "TRUE" : "FALSE", bPrepared ? "TRUE" : "FALSE" );
		return FALSE;
	}

	if ( bUseSQLite )
	{
		if ( !pSQLiteStmt )
			return FALSE;

		sqlite3_stmt * stmt = (sqlite3_stmt*)pSQLiteStmt;
		int rc = SQLITE_OK;

		if ( !pParameter || eDataType == PARAMTYPE_Null )
		{
			rc = sqlite3_bind_null( stmt, iPosition );
		}
		else
		{
			switch ( eDataType )
			{
				case PARAMTYPE_Byte:
					rc = sqlite3_bind_int( stmt, iPosition, (int)( *(unsigned char*)pParameter ) );
					break;
				case PARAMTYPE_Short:
					rc = sqlite3_bind_int( stmt, iPosition, (int)( *(short*)pParameter ) );
					break;
				case PARAMTYPE_Integer:
					rc = sqlite3_bind_int( stmt, iPosition, *(int*)pParameter );
					break;
				case PARAMTYPE_Int64:
					rc = sqlite3_bind_int64( stmt, iPosition, (sqlite3_int64)( *(signed __int64*)pParameter ) );
					break;
				case PARAMTYPE_Float:
					rc = sqlite3_bind_double( stmt, iPosition, (double)( *(float*)pParameter ) );
					break;
				case PARAMTYPE_String:
				{
					const char * s = (const char*)pParameter;
					int len = ( iSize > 0 ) ? (int)strnlen( s, (size_t)iSize ) : (int)strlen( s );
					rc = sqlite3_bind_text( stmt, iPosition, s, len, SQLITE_TRANSIENT );
					break;
				}
				case PARAMTYPE_Binary:
					rc = sqlite3_bind_blob( stmt, iPosition, pParameter, iSize, SQLITE_TRANSIENT );
					break;
				case PARAMTYPE_Time:
				{
					SYSTEMTIME * st = (SYSTEMTIME*)pParameter;
					char szTime[64] = { 0 };
					if ( st->wYear == 0 )
						rc = sqlite3_bind_null( stmt, iPosition );
					else
					{
						sprintf_s( szTime, "%04d-%02d-%02d %02d:%02d:%02d",
							st->wYear, st->wMonth, st->wDay, st->wHour, st->wMinute, st->wSecond );
						rc = sqlite3_bind_text( stmt, iPosition, szTime, -1, SQLITE_TRANSIENT );
					}
					break;
				}
				default:
					rc = sqlite3_bind_null( stmt, iPosition );
					break;
			}
		}

		if ( rc != SQLITE_OK )
		{
			LOGERROR( "[SQLite %s : %d : %d][BindParameterInput()] Error pos=%d: %s", szDatabaseName, eID, iUniqueSubID, iPosition, sqlite3_errmsg( (sqlite3*)pSQLiteDB ) );
			return FALSE;
		}
		return TRUE;
	}

	int iType		= 0;
	int iSQLType	= 0;
	int iLen		= 0;
	SQLINTEGER * piInputOutput = BlockNext();

	switch ( eDataType )
	{
		case PARAMTYPE_Byte:
			iType = SQL_C_TINYINT;
			iSQLType = SQL_TINYINT;
			*piInputOutput = 0;
			break;
		case PARAMTYPE_Integer:
			iType = SQL_C_LONG;
			iSQLType = SQL_INTEGER;
			*piInputOutput = 0;
			break;
		case PARAMTYPE_Short:
			iType = SQL_C_SHORT;
			iSQLType = SQL_INTEGER;
			*piInputOutput = 0;
			break;
		case PARAMTYPE_String:
			iType = SQL_C_CHAR;
			iSQLType = SQL_VARCHAR;
			iLen = lstrlenA( (char*)pParameter );
			*piInputOutput = SQL_NTS;
			break;
		case PARAMTYPE_Float:
			iType = SQL_C_FLOAT;
			iSQLType = SQL_REAL;
			*piInputOutput = 0;
			break;
		case PARAMTYPE_Int64:
			iType = SQL_C_SBIGINT;
			iSQLType = SQL_BIGINT;
			*piInputOutput = 0;
			break;
		case PARAMTYPE_Time:
			iType = SQL_C_TIMESTAMP;
			iSQLType = SQL_TYPE_TIMESTAMP;
			*piInputOutput = 0;
			break;
		case PARAMTYPE_Binary:
			iType = SQL_C_BINARY;
			iSQLType = SQL_BINARY;
			iLen = iSize;
			*piInputOutput = iSize;
			break;
		default:
			break;
	}

	if ( SQLBindParameter( hStatement, iPosition, SQL_PARAM_INPUT, iType, iSQLType, iLen, 0, pParameter, 0, piInputOutput ) == SQL_ERROR )
	{
		LOGERROR( "[DB %s : %d : %d][BindParameterInput()] Error : %s", szDatabaseName, eID, iUniqueSubID, szQuery );
		show_errorSQL( SQL_HANDLE_STMT, hStatement );
		return FALSE;
	}
	return TRUE;
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, BYTE * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Byte )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, short * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Short )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, unsigned short * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Short )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, int * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Integer )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, unsigned int * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Integer )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter, 0 );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, SYSTEMTIME * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Time )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter, 0 );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, signed __int64 * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Int64 )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter, 0 );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, uint64_t * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Int64 )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, unsigned long * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Integer )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter, 0 );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, long * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Integer )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter, 0 );
}

BOOL SQLConnection::GetBinaryData( int iPosition, void * pParameter, int iSize )
{
	return GetDataInternal( iPosition, EDatabaseDataType::PARAMTYPE_Binary, pParameter, iSize );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, char * pParameter, int iSize )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_String )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter, iSize );
}

BOOL SQLConnection::GetData( int iPosition, EDatabaseDataType eDataType, float * pParameter )
{
	if ( eDataType != EDatabaseDataType::PARAMTYPE_Float )
		LOGERROR( "Wrong data type for query '%s' at pos: %d. Can cause memory corruption", szQuery, iPosition );
	return GetDataInternal( iPosition, eDataType, (void *)pParameter, 0 );
}

BOOL SQLConnection::GetDataInternal( int iPosition, EDatabaseDataType eDataType, void * pParameter, int iSize )
{
	if ( !bOpen || !bPrepared )
	{
		LOGERROR( "[DB %s : %d : %d ][GetData()] : %s [%s,%s]", szDatabaseName, eID, iUniqueSubID, szQuery, bOpen ? "TRUE" : "FALSE", bPrepared ? "TRUE" : "FALSE" );
		return FALSE;
	}

	if ( bUseSQLite )
	{
		if ( !pSQLiteStmt || !pParameter )
			return FALSE;

		sqlite3_stmt * stmt = (sqlite3_stmt*)pSQLiteStmt;
		int col = iPosition - 1;
		if ( col < 0 || col >= sqlite3_column_count( stmt ) )
			return FALSE;

		int colType = sqlite3_column_type( stmt, col );
		switch ( eDataType )
		{
			case PARAMTYPE_Byte:
				*(BYTE*)pParameter = ( colType == SQLITE_NULL ) ? 0 : (BYTE)sqlite3_column_int( stmt, col );
				break;
			case PARAMTYPE_Short:
				*(short*)pParameter = ( colType == SQLITE_NULL ) ? 0 : (short)sqlite3_column_int( stmt, col );
				break;
			case PARAMTYPE_Integer:
				*(int*)pParameter = ( colType == SQLITE_NULL ) ? 0 : sqlite3_column_int( stmt, col );
				break;
			case PARAMTYPE_Int64:
				*(signed __int64*)pParameter = ( colType == SQLITE_NULL ) ? 0 : (signed __int64)sqlite3_column_int64( stmt, col );
				break;
			case PARAMTYPE_Float:
				*(float*)pParameter = ( colType == SQLITE_NULL ) ? 0.0f : (float)sqlite3_column_double( stmt, col );
				break;
			case PARAMTYPE_String:
			{
				char * out = (char*)pParameter;
				if ( iSize <= 0 )
				{
					WARN( "[SQLite %s : %d : %d][GetData()] Length is 0 for String at pos %d", szDatabaseName, eID, iUniqueSubID, iPosition );
					return FALSE;
				}
				if ( colType == SQLITE_NULL )
				{
					out[0] = 0;
				}
				else
				{
					const unsigned char * txt = sqlite3_column_text( stmt, col );
					if ( txt )
					{
						strncpy_s( out, (size_t)iSize, (const char*)txt, _TRUNCATE );
					}
					else
					{
						out[0] = 0;
					}
				}
				break;
			}
			case PARAMTYPE_Binary:
			{
				if ( iSize <= 0 )
					return FALSE;
				ZeroMemory( pParameter, (size_t)iSize );
				if ( colType != SQLITE_NULL )
				{
					const void * blob = sqlite3_column_blob( stmt, col );
					int bytes = sqlite3_column_bytes( stmt, col );
					if ( blob && bytes > 0 )
					{
						int toCopy = ( bytes < iSize ) ? bytes : iSize;
						memcpy( pParameter, blob, (size_t)toCopy );
					}
				}
				break;
			}
			case PARAMTYPE_Time:
			{
				SYSTEMTIME * st = (SYSTEMTIME*)pParameter;
				ZeroMemory( st, sizeof( SYSTEMTIME ) );
				if ( colType != SQLITE_NULL )
				{
					const unsigned char * txt = sqlite3_column_text( stmt, col );
					if ( txt )
						ParseSQLiteDateTimeToSystemTime( (const char*)txt, st );
				}
				break;
			}
			default:
				return FALSE;
		}
		return TRUE;
	}

	int iType				= 0;
	SQLINTEGER iDataSize	= 0;
	void * pParam			= pParameter;
	int iSizeParam			= iSize;
	SQL_TIMESTAMP_STRUCT	sTimeStamp;

	switch ( eDataType )
	{
		case PARAMTYPE_Byte:
			iType = SQL_C_TINYINT;
			break;
		case PARAMTYPE_Integer:
			iType = SQL_C_LONG;
			break;
		case PARAMTYPE_Short:
			iType = SQL_C_SHORT;
			break;
		case PARAMTYPE_String:
			iType = SQL_C_CHAR;
			if ( iSize == 0 )
				WARN("[DB %s : %d : %d][GetData()] Length is 0 for String GetData at pos %d for query '%s'", szDatabaseName, eID, iUniqueSubID, iPosition, szQuery);
			break;
		case PARAMTYPE_Float:
			iType = SQL_C_FLOAT;
			break;
		case PARAMTYPE_Int64:
			iType = SQL_C_SBIGINT;
			break;
		case PARAMTYPE_Time:
			iType		= SQL_C_TYPE_TIMESTAMP;
			pParam		= &sTimeStamp;
			iSizeParam	= 23;
			break;
		case PARAMTYPE_Binary:
			iType = SQL_C_BINARY;
			break;
		default:
			break;
	}

	if ( SQLGetData( hStatement, iPosition, iType, pParam, iSizeParam, &iDataSize ) == SQL_ERROR )
	{
		LOGERROR( "[DB %s : %d : %d][GetData()] Error : %d : %s", szDatabaseName, eID, iUniqueSubID, iPosition, szQuery );
		show_errorSQL( SQL_HANDLE_STMT, hStatement );
		return FALSE;
	}

	if ( eDataType == PARAMTYPE_Time )
		SQLTimeStampToSystemTime( (SYSTEMTIME*)pParameter, &sTimeStamp );

	return TRUE;
}

BOOL SQLConnection::GetColumnName( int iPosition, void * pParameter, int iSize )
{
	if ( !bOpen || !bPrepared )
	{
		LOGERROR( "[DB %s : %d : %d][GetColumnName()] : %s [%s,%s]", szDatabaseName, eID, iUniqueSubID, szQuery, bOpen ? "TRUE" : "FALSE", bPrepared ? "TRUE" : "FALSE" );
		return FALSE;
	}

	if ( bUseSQLite )
	{
		if ( !pSQLiteStmt || !pParameter || iSize <= 0 )
			return FALSE;
		const char * name = sqlite3_column_name( (sqlite3_stmt*)pSQLiteStmt, iPosition - 1 );
		if ( !name )
			return FALSE;
		strncpy_s( (char*)pParameter, (size_t)iSize, name, _TRUNCATE );
		return TRUE;
	}

	SQLSMALLINT cbSize = 0;
	SQLSMALLINT cbDataType = 0;
	SQLUINTEGER cbColumn = 0;
	SQLSMALLINT cbScale = 0;
	SQLSMALLINT uNullType = 0;

	if ( SQLDescribeColA( hStatement, iPosition, (SQLCHAR*)pParameter, iSize, &cbSize, &cbDataType, &cbColumn, &cbScale, &uNullType ) == SQL_ERROR )
	{
		LOGERROR( "[DB %s : %d : %d][GetColumnName()] Error : %d : %s", szDatabaseName, eID, iUniqueSubID, iPosition, szQuery );
		show_errorSQL( SQL_HANDLE_STMT, hStatement );
		return FALSE;
	}
	return TRUE;
}

BOOL SQLConnection::GetColumnCount( int & iCount )
{
	if ( !bOpen || !bPrepared )
	{
		LOGERROR( "[DB %s : %d : %d][GetColumnCount()] : %s [%s,%s]", szDatabaseName, eID, iUniqueSubID, szQuery, bOpen ? "TRUE" : "FALSE", bPrepared ? "TRUE" : "FALSE" );
		return FALSE;
	}

	if ( bUseSQLite )
	{
		if ( !pSQLiteStmt )
		{
			iCount = 0;
			return FALSE;
		}
		iCount = sqlite3_column_count( (sqlite3_stmt*)pSQLiteStmt );
		return TRUE;
	}

	iCount = 0;
	SQLSMALLINT cbCount = 0;
	if ( SQLNumResultCols( hStatement, &cbCount ) == SQL_ERROR )
	{
		LOGERROR( "[DB %s : %d : %d][GetColumnCount()] Error : %s", szDatabaseName, eID, iUniqueSubID, szQuery );
		show_errorSQL( SQL_HANDLE_STMT, hStatement );
		return FALSE;
	}
	iCount = (int)cbCount;
	return TRUE;
}

EDatabaseDataType SQLConnection::GetColumnType( const char * pszTableName, const char * pszColumnName )
{
	EDatabaseDataType i = PARAMTYPE_Null;

	if ( bUseSQLite )
	{
		if ( !pSQLiteDB || !pszTableName || !pszColumnName )
			return PARAMTYPE_Null;

		std::lock_guard<std::recursive_mutex> lock( g_SQLiteMutex );
		std::string pragma = std::string( "PRAGMA table_info(\"" ) + pszTableName + "\");";
		sqlite3_stmt * stmt = nullptr;
		if ( sqlite3_prepare_v2( (sqlite3*)pSQLiteDB, pragma.c_str(), -1, &stmt, nullptr ) == SQLITE_OK && stmt )
		{
			while ( sqlite3_step( stmt ) == SQLITE_ROW )
			{
				const char * cname = (const char*)sqlite3_column_text( stmt, 1 );
				const char * ctype = (const char*)sqlite3_column_text( stmt, 2 );
				if ( cname && STRINGCOMPAREI( cname, pszColumnName ) )
				{
					std::string lt = ctype ? ToLowerAscii( ctype ) : "";
					if ( lt.find( "bigint" ) != std::string::npos || lt.find( "int64" ) != std::string::npos )
						i = PARAMTYPE_Int64;
					else if ( lt.find( "tinyint" ) != std::string::npos )
						i = PARAMTYPE_Byte;
					else if ( lt.find( "smallint" ) != std::string::npos )
						i = PARAMTYPE_Short;
					else if ( lt.find( "int" ) != std::string::npos || lt.find( "bit" ) != std::string::npos )
						i = PARAMTYPE_Integer;
					else if ( lt.find( "real" ) != std::string::npos || lt.find( "float" ) != std::string::npos || lt.find( "double" ) != std::string::npos )
						i = PARAMTYPE_Float;
					else if ( lt.find( "blob" ) != std::string::npos || lt.find( "binary" ) != std::string::npos )
						i = PARAMTYPE_Binary;
					else
						i = PARAMTYPE_String;
					break;
				}
			}
			sqlite3_finalize( stmt );
		}
		return i;
	}

	char szResult[64] = { 0 };
	if ( Prepare( "SELECT DATA_TYPE FROM INFORMATION_SCHEMA.COLUMNS WHERE TABLE_NAME=? AND COLUMN_NAME=?" ) )
	{
		BindParameterInput( 1, PARAMTYPE_String, (char*)pszTableName, STRLEN( pszTableName ) );
		BindParameterInput( 2, PARAMTYPE_String, (char*)pszColumnName, STRLEN( pszColumnName ) );
		if ( Execute() && Fetch() )
		{
			GetDataInternal( 1, PARAMTYPE_String, szResult, _countof( szResult ) );
			if ( STRINGCOMPAREI( szResult, "varchar" ) )
				i = PARAMTYPE_String;
			else if ( STRINGCOMPAREI( szResult, "tinyint" ) )
				i = PARAMTYPE_Byte;
			else if ( STRINGCOMPAREI( szResult, "smallint" ) )
				i = PARAMTYPE_Short;
			else if ( STRINGCOMPAREI( szResult, "int" ) )
				i = PARAMTYPE_Integer;
			else if ( STRINGCOMPAREI( szResult, "real" ) )
				i = PARAMTYPE_Float;
			else if ( STRINGCOMPAREI( szResult, "bigint" ) )
				i = PARAMTYPE_Int64;
		}
	}
	return i;
}

BOOL SQLConnection::Fetch()
{
	if ( !bOpen || !bPrepared )
	{
		LOGERROR( "[DB %s : %d : %d][Fetch()] : %s [%s,%s]", szDatabaseName, eID, iUniqueSubID, szQuery, bOpen ? "TRUE" : "FALSE", bPrepared ? "TRUE" : "FALSE" );
		return FALSE;
	}

	if ( bUseSQLite )
	{
		if ( !pSQLiteStmt || !bSQLiteReadyToFetch )
			return FALSE;
		std::lock_guard<std::recursive_mutex> lock( g_SQLiteMutex );
		int rc = sqlite3_step( (sqlite3_stmt*)pSQLiteStmt );
		if ( rc == SQLITE_ROW )
			return TRUE;
		if ( rc != SQLITE_DONE )
			LOGERROR( "[SQLite %s : %d : %d][Fetch()] Error: %s | Query: %s", szDatabaseName, eID, iUniqueSubID, sqlite3_errmsg( (sqlite3*)pSQLiteDB ), strSQLiteQuery.c_str() );
		bSQLiteReadyToFetch = false;
		return FALSE;
	}

	if ( !SQL_SUCCEEDED( SQLFetch( hStatement ) ) )
		return FALSE;
	return TRUE;
}

BOOL SQLConnection::Close()
{
	if ( !bOpen )
		return FALSE;

#ifdef MEASURE_SQL_EXECUTION_TIME
	if ( eID != DATABASEID_LogDB_DatabaseLog &&
		 eID != DATABASEID_LogDB_PacketLog )
	{
		if ( sDBStat.find( this->iUniqueSubID ) == sDBStat.end() )
		{
			sDBStat.insert( { this->iUniqueSubID, DatabaseStat{} } );
			sDBStat[this->iUniqueSubID].fMinDuration = 10000.0;
		}
		duration<double, std::milli> ms_double = high_resolution_clock::now() - startTime;
		double fDuration = ms_double.count();
		sDBStat[this->iUniqueSubID].iCounter += 1;
		sDBStat[this->iUniqueSubID].fTotalDuration += static_cast<float>( fDuration );
		if ( fDuration > sDBStat[this->iUniqueSubID].fMaxDuration )
			sDBStat[this->iUniqueSubID].fMaxDuration = static_cast<float>( fDuration );
		if ( fDuration < sDBStat[this->iUniqueSubID].fMinDuration )
			sDBStat[this->iUniqueSubID].fMinDuration = static_cast<float>( fDuration );
		sDBStat[this->iUniqueSubID].iCounter += 1;

		if ( TIME > uNextDBLogTime )
		{
			if ( sDBStat[this->iUniqueSubID].iCounter > 0 )
			{
				LogDatabaseStats();
				sDBStat.clear();
			}
#ifdef DEBUG
			uNextDBLogTime = TIME + 10;
#else
			uNextDBLogTime = TIME + 600;
#endif
		}
	}
#endif

	Clear();
	bOpen = FALSE;
	LeaveCriticalSection( &sCriticalSection );
	return TRUE;
}

BOOL SQLConnection::Clear()
{
	if ( bUseSQLite )
	{
		if ( pSQLiteStmt )
		{
			sqlite3_finalize( (sqlite3_stmt*)pSQLiteStmt );
			pSQLiteStmt = nullptr;
		}
		bSQLiteReadyToFetch = false;
		iSQLiteLastChanges = 0;
		strSQLiteQuery.clear();
		BlockFree();
		ZeroMemory( szQuery, _countof( szQuery ) );
		bPrepared = FALSE;
		return TRUE;
	}

	SQLCancel( hStatement );
	SQLFreeStmt( hStatement, SQL_CLOSE );
	SQLFreeStmt( hStatement, SQL_UNBIND );
	SQLFreeStmt( hStatement, SQL_RESET_PARAMS );
	BlockFree();
	ZeroMemory( szQuery, _countof( szQuery ) );
	bPrepared = FALSE;
	return TRUE;
}

SQLConnection * SQLConnection::GetConnection( EDatabaseID eDatabaseID, int iUniqueSubID )
{
	for ( const auto v : vSQLConnection )
	{
		if ( v->eID == eDatabaseID )
		{
			v->SetUniqueSubID( iUniqueSubID );
			return v;
		}
	}
	return NULL;
}
