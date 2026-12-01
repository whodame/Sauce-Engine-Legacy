//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
// $Workfile:     $
// $Date:         $
//
//-----------------------------------------------------------------------------
// $Log: $
//
// $NoKeywords: $
//=============================================================================//

#define	USED

#include <windows.h>
#include "cmdlib.h"
#define NO_THREAD_NAMES
#include "threads.h"
#include "pacifier.h"

#ifdef MAPBASE
#define	MAX_THREADS	MAX_TOOL_THREADS
#else
#define	MAX_THREADS	16
#endif


class CRunThreadsData
{
public:
	int m_iThread;
	void *m_pUserData;
	RunThreadsFn m_Fn;
};

CRunThreadsData g_RunThreadsData[MAX_THREADS];


#ifdef _WIN32
volatile LONG	dispatch;
#else
volatile int32	dispatch;
#endif
int		workcount;
qboolean		pacifier;
#ifdef _WIN32
static volatile LONG s_lastPacifierTick = -1;
#else
static volatile int32 s_lastPacifierTick = -1;
#endif

qboolean	threaded;
bool g_bLowPriorityThreads = false;

HANDLE g_ThreadHandles[MAX_THREADS];



/*
=============
GetThreadWork

=============
*/
int	GetThreadWork (void)
{
#ifdef _WIN32
	LONG r = InterlockedIncrement( &dispatch ) - 1;
#else
	int32 r = __sync_fetch_and_add( &dispatch, 1 );
#endif
	if ( r >= workcount )
		return -1;

	if ( pacifier && workcount > 0 )
	{
#ifdef _WIN32
		LONG tick = (LONG)( ( (int64)r * 40 ) / workcount );
		LONG prev = s_lastPacifierTick;
		if ( tick > prev && InterlockedCompareExchange( &s_lastPacifierTick, tick, prev ) == prev )
#else
		int32 tick = (int32)( ( (int64)r * 40 ) / workcount );
		int32 prev = s_lastPacifierTick;
		if ( tick > prev && __sync_val_compare_and_swap( &s_lastPacifierTick, prev, tick ) == prev )
#endif
		{
			ThreadLock();
			UpdatePacifier( (float)r / (float)workcount );
			ThreadUnlock();
		}
	}

	return (int)r;
}


ThreadWorkerFn workfunction;

void ThreadWorkerFunction( int iThread, void *pUserData )
{
	int		work;

	while (1)
	{
		work = GetThreadWork ();
		if (work == -1)
			break;
		 
		workfunction( iThread, work );
	}
}

void RunThreadsOnIndividual (int workcnt, qboolean showpacifier, ThreadWorkerFn func)
{
#ifdef MAPBASE
	if (numthreads == -(MAX_TOOL_THREADS + 1))
#else
	if (numthreads == -1)
#endif
		ThreadSetDefault ();
	
	workfunction = func;
	RunThreadsOn (workcnt, showpacifier, ThreadWorkerFunction);
}


/*
===================================================================

WIN32

===================================================================
*/

#ifdef MAPBASE
int		numthreads = -(MAX_TOOL_THREADS + 1);
#else
int		numthreads = -1;
#endif
CRITICAL_SECTION		crit;
static int enter;


class CCritInit
{
public:
	CCritInit()
	{
		InitializeCriticalSection (&crit);
	}
} g_CritInit;



void SetLowPriority()
{
	SetPriorityClass( GetCurrentProcess(), IDLE_PRIORITY_CLASS );
}


// Threads can be negative; if so, they will be subtracted from the total thread count.
void ThreadSetDefault (void)
{
	SYSTEM_INFO info;

#ifdef MAPBASE
	if (numthreads == -(MAX_TOOL_THREADS + 1))	// not set manually
	{
		GetSystemInfo (&info);
		numthreads = info.dwNumberOfProcessors;
		if (numthreads < 1)
			numthreads = 1;
		else if (numthreads > MAX_THREADS)
			numthreads = MAX_THREADS;
	}

	if (numthreads <= 0)
	{
		GetSystemInfo(&info);
		numthreads = (int)info.dwNumberOfProcessors + numthreads;
		if (numthreads <= 0)
			Error("\nIncrease the number of threads! Threads: %i, they cannot be negative or 0.\n", numthreads);
		if (numthreads > MAX_THREADS)
			numthreads = MAX_THREADS;
	}
#else
	if (numthreads == -1)	// not set manually
	{
		GetSystemInfo (&info);
		numthreads = info.dwNumberOfProcessors;
		if (numthreads < 1 || numthreads > 32)
			numthreads = 1;
	}
#endif

	Msg ("%i threads\n", numthreads);
}


void ThreadLock (void)
{
	if (!threaded)
		return;
	EnterCriticalSection (&crit);
	if (enter)
		Error ("Recursive ThreadLock\n");
	enter = 1;
}

void ThreadUnlock (void)
{
	if (!threaded)
		return;
	if (!enter)
		Error ("ThreadUnlock without lock\n");
	enter = 0;
	LeaveCriticalSection (&crit);
}


// This runs in the thread and dispatches a RunThreadsFn call.
DWORD WINAPI InternalRunThreadsFn( LPVOID pParameter )
{
	CRunThreadsData *pData = (CRunThreadsData*)pParameter;
	pData->m_Fn( pData->m_iThread, pData->m_pUserData );
	return 0;
}


void RunThreads_Start( RunThreadsFn fn, void *pUserData, ERunThreadsPriority ePriority )
{
	Assert( numthreads > 0 );
	threaded = true;

	if ( numthreads > MAX_TOOL_THREADS )
		numthreads = MAX_TOOL_THREADS;

	for ( int i=0; i < numthreads ;i++ )
	{
		g_RunThreadsData[i].m_iThread = i;
		g_RunThreadsData[i].m_pUserData = pUserData;
		g_RunThreadsData[i].m_Fn = fn;

		DWORD dwDummy;
		g_ThreadHandles[i] = CreateThread(
		   NULL,	// LPSECURITY_ATTRIBUTES lpsa,
		   0,		// DWORD cbStack,
		   InternalRunThreadsFn,	// LPTHREAD_START_ROUTINE lpStartAddr,
		   &g_RunThreadsData[i],	// LPVOID lpvThreadParm,
		   0,			// DWORD fdwCreate,
		   &dwDummy );

		if ( ePriority == k_eRunThreadsPriority_UseGlobalState )
		{
			if( g_bLowPriorityThreads )
				SetThreadPriority( g_ThreadHandles[i], THREAD_PRIORITY_LOWEST );
		}
		else if ( ePriority == k_eRunThreadsPriority_Idle )
		{
			SetThreadPriority( g_ThreadHandles[i], THREAD_PRIORITY_IDLE );
		}
	}
}


void RunThreads_End()
{
	WaitForMultipleObjects( numthreads, g_ThreadHandles, TRUE, INFINITE );
	for ( int i=0; i < numthreads; i++ )
		CloseHandle( g_ThreadHandles[i] );

	threaded = false;
}
	

/*
=============
RunThreadsOn
=============
*/
void RunThreadsOn( int workcnt, qboolean showpacifier, RunThreadsFn fn, void *pUserData )
{
	int		start, end;

	start = Plat_FloatTime();
	dispatch = 0;
	s_lastPacifierTick = -1;
	workcount = workcnt;
	StartPacifier("");
	pacifier = showpacifier;

#ifdef _PROFILE
	threaded = false;
	(*func)( 0 );
	return;
#endif

	
	RunThreads_Start( fn, pUserData );
	RunThreads_End();


	end = Plat_FloatTime();
	if (pacifier)
	{
		EndPacifier(false);
		printf (" (%i)\n", end-start);
	}
}


