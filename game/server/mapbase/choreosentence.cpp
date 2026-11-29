//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: VCD-based dynamic sentences (native 64-bit).
//
//==================================================================================//

#include "cbase.h"
#include "utldict.h"
#include "utlrbtree.h"
#include "filesystem.h"
#include "engine/IEngineSound.h"
#include "SoundEmitterSystem/isoundemittersystembase.h"
#include "soundchars.h"
#include "ai_speech.h"
#include "mapbase/choreosentence.h"
#include "mapbase/matchers.h"
#include "mapbase/vscript_runtime.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#define IsVirtualWord( pszWord ) ( ( pszWord ) && ( pszWord )[0] == 'V' && ( pszWord )[1] == '_' )
#define RemoveVirtualPrefix( pszWord ) ( IsVirtualWord( pszWord ) ? ( ( pszWord ) + 2 ) : ( pszWord ) )

extern ISoundEmitterSystemBase *soundemitterbase;

struct CChoreoEntityContextAccess : public CBaseEntity
{
	int FindContext( const char *name ) const { return FindContextByName( name ); }
	const char *GetContextVal( int idx ) const { return GetContextValue( idx ); }
};

class CChoreoSentenceSystem : public CAutoGameSystem
{
public:
	struct VirtualWord_t
	{
		char szWord[MAX_CHOREO_SENTENCE_VIRTUAL_WORD_LEN];
	};

	struct VirtualWordDefinition_t
	{
		VirtualWordDefinition_t() : pszCondition( "" ), nConditionType( 0 ) {}
		VirtualWordDefinition_t( const VirtualWordDefinition_t &src )
			: pszCondition( src.pszCondition )
			, nConditionType( src.nConditionType )
		{
			m_Words.RemoveAll();
			m_Words.AddVectorToTail( src.m_Words );
		}

		const char *pszCondition;
		int nConditionType;
		CUtlVector< VirtualWord_t > m_Words;
	};

	struct VirtualWordDefinitionList_t
	{
		VirtualWordDefinitionList_t() : pszCriterion( "" ) {}
		VirtualWordDefinitionList_t( const VirtualWordDefinitionList_t &src )
			: pszCriterion( src.pszCriterion )
			, m_DefaultWordDefinition( src.m_DefaultWordDefinition )
		{
			m_WordDefinitions.RemoveAll();
			m_WordDefinitions.EnsureCapacity( src.m_WordDefinitions.Count() );
			FOR_EACH_DICT_FAST( src.m_WordDefinitions, i )
				m_WordDefinitions.Insert( src.m_WordDefinitions.GetElementName( i ), src.m_WordDefinitions[i] );
		}

		const char *pszCriterion;
		VirtualWordDefinition_t m_DefaultWordDefinition;
		CUtlDict< VirtualWordDefinition_t, int > m_WordDefinitions;
	};

	struct SentenceContextPrerequisite_t
	{
		SentenceContextPrerequisite_t() : pszContextName( "" ), pszCondition( "" ), nConditionType( 0 ) {}
		SentenceContextPrerequisite_t( const SentenceContextPrerequisite_t &src )
			: pszContextName( src.pszContextName )
			, pszCondition( src.pszCondition )
			, nConditionType( src.nConditionType )
		{
		}

		const char *pszContextName;
		const char *pszCondition;
		int nConditionType;
	};

	enum
	{
		ConditionType_None = 0,
		ConditionType_Context,
		ConditionType_VScript,
		ConditionType_DistTo,
		ConditionType_DirTo,
		ConditionType_GridX,
		ConditionType_GridY,
	};

	CChoreoSentenceSystem()
		: CAutoGameSystem( "CChoreoSentenceSystem" )
		, m_Strings( 256, 0, &StringLessThan )
	{
	}
	~CChoreoSentenceSystem() { PurgeSentences(); }

	virtual bool Init()
	{
		LoadChoreoSentenceManifest( "scripts/choreosentences_manifest.txt" );
		return true;
	}

	virtual void Shutdown()
	{
		PurgeSentences();
	}

	void LoadChoreoSentenceManifest( const char *pszFile )
	{
		if ( !pszFile || !pszFile[0] )
			return;

		KeyValuesAD pManifest( "ChoreoSentencesManifest" );
		if ( pManifest->LoadFromFile( filesystem, pszFile, "GAME" ) )
		{
			FOR_EACH_SUBKEY( pManifest, pSubKey )
			{
				LoadChoreoSentenceFile( pSubKey->GetString() );
			}
		}
	}

	void LoadChoreoSentenceFile( const char *pszFile )
	{
		if ( !pszFile || !pszFile[0] )
			return;

		KeyValuesAD pManifest( "ChoreoSentences" );
		if ( !pManifest->LoadFromFile( filesystem, pszFile, "GAME" ) )
			return;

		// Context Prerequisites
		KeyValues *pPrereqs = pManifest->FindKey( "SentenceContextPrerequisites" );
		if ( pPrereqs )
		{
			FOR_EACH_SUBKEY( pPrereqs, pSubKey )
			{
				KeyValues *pCondition = pSubKey->GetFirstSubKey();
				if ( pCondition )
				{
					int i = m_ContextPrerequisites.AddToTail();
					m_ContextPrerequisites[i].nConditionType = DeduceCondition( pCondition->GetName(), V_strlen( pCondition->GetName() ) );
					m_ContextPrerequisites[i].pszContextName = AllocateString( pSubKey->GetName() );
					m_ContextPrerequisites[i].pszCondition = AllocateString( pCondition->GetString() );
				}
			}
		}

		// Virtual Words
		KeyValues *pVirtualWords = pManifest->FindKey( "VirtualWords" );
		if ( pVirtualWords )
		{
			FOR_EACH_SUBKEY( pVirtualWords, pSubKey )
			{
				KeyValues *pMatches = pSubKey->FindKey( "matches" );
				if ( pMatches )
				{
					int i = m_VirtualWordLists.Insert( RemoveVirtualPrefix( pSubKey->GetName() ) );
					m_VirtualWordLists[i].pszCriterion = AllocateString( pSubKey->GetString( "criterion", "" ) );

					bool bFirst = true;
					FOR_EACH_SUBKEY( pMatches, pWordList )
					{
						if ( bFirst )
						{
							if ( LoadVirtualWordDefinitionFromKV( pWordList, m_VirtualWordLists[i].m_DefaultWordDefinition, pSubKey->GetName() ) )
								bFirst = false;
						}
						else
						{
							int i2 = m_VirtualWordLists[i].m_WordDefinitions.Insert( pWordList->GetName() );
							if ( !LoadVirtualWordDefinitionFromKV( pWordList, m_VirtualWordLists[i].m_WordDefinitions[i2], pSubKey->GetName() ) )
								m_VirtualWordLists[i].m_WordDefinitions.RemoveAt( i2 );
						}
					}
				}
				else
				{
					int i = m_VirtualWords.Insert( RemoveVirtualPrefix( pSubKey->GetName() ) );
					if ( !LoadVirtualWordDefinitionFromKV( pSubKey, m_VirtualWords[i], pSubKey->GetName() ) )
						m_VirtualWords.RemoveAt( i );
				}
			}
		}

		// Sentences
		KeyValues *pSentences = pManifest->FindKey( "Sentences" );
		if ( pSentences )
		{
			FOR_EACH_SUBKEY( pSentences, pSetKey )
			{
				FOR_EACH_SUBKEY( pSetKey, pSubKey )
				{
					if ( pSubKey->GetName() && *pSubKey->GetString() )
					{
						int i = m_Sentences.Insert( pSubKey->GetName() );

						char szPathName[MAX_PATH];
						V_strncpy( szPathName, pSetKey->GetName(), sizeof( szPathName ) );
						V_FixSlashes( szPathName );
						m_Sentences[i].pszPrefix = AllocateString( szPathName );

						ParseChoreoSentence( NULL, pSubKey->GetString(), m_Sentences[i] );
						m_Sentences[i].pszName = m_Sentences.GetElementName( i );
					}
				}
			}
		}
	}

	bool LoadVirtualWordDefinitionFromKV( KeyValues *pWordList, VirtualWordDefinition_t &wordDefinition, const char *pszWordName )
	{
		KeyValues *pCondition = pWordList->FindKey( "condition" );
		if ( pCondition )
		{
			const char *pszCondStr = pCondition->GetString();
			int nStrLen = V_strlen( pszCondStr );
			const char *pColon = V_strnchr( pszCondStr, ':', nStrLen );
			if ( pColon )
			{
				wordDefinition.pszCondition = AllocateString( pColon + 1 );
				wordDefinition.nConditionType = DeduceCondition( pszCondStr, (int)( pColon - pszCondStr ) );
			}
			else
			{
				wordDefinition.pszCondition = "";
				wordDefinition.nConditionType = DeduceCondition( pszCondStr, nStrLen );
			}
		}
		else
		{
			wordDefinition.nConditionType = ConditionType_None;
			wordDefinition.pszCondition = "";
		}

		KeyValues *pWords = pWordList->FindKey( "words" );
		if ( pWords )
		{
			FOR_EACH_SUBKEY( pWords, pWord )
			{
				int i = wordDefinition.m_Words.AddToTail();
				V_strncpy( wordDefinition.m_Words[i].szWord, pWord->GetString(), sizeof( wordDefinition.m_Words[i].szWord ) );
			}
		}
		else
		{
			pWords = pWordList->FindKey( "words_from" );
			if ( pWords )
			{
				const char *pszWordsTarget = RemoveVirtualPrefix( pWords->GetString() );
				int idx = m_VirtualWords.Find( pszWordsTarget );
				if ( idx != m_VirtualWords.InvalidIndex() )
				{
					wordDefinition.m_Words.AddVectorToTail( m_VirtualWords[idx].m_Words );
				}
			}
		}

		if ( wordDefinition.m_Words.Count() <= 0 )
		{
			Warning( "ChoreoSentence: No words found on virtual word \"%s\"\n", pszWordName );
			return false;
		}
		return true;
	}

	void PurgeSentences()
	{
		m_ContextPrerequisites.RemoveAll();
		m_VirtualWordLists.RemoveAll();
		m_VirtualWords.RemoveAll();
		m_Sentences.RemoveAll();

		for ( unsigned short i = m_Strings.FirstInorder(); i != m_Strings.InvalidIndex(); i = m_Strings.NextInorder( i ) )
		{
			delete[] m_Strings[i];
		}
		m_Strings.Purge();
	}

	void PrintEverything()
	{
		Msg( "CONTEXT PREREQUISITES (%d)\n\n", m_ContextPrerequisites.Count() );
		FOR_EACH_VEC( m_ContextPrerequisites, i )
		{
			Msg( "\t\"%s\"\n\t\tCondition: %i (\"%s\")\n\n",
				m_ContextPrerequisites[i].pszContextName,
				m_ContextPrerequisites[i].nConditionType,
				m_ContextPrerequisites[i].pszCondition );
		}

		Msg( "VIRTUAL WORDS (%u)\n\n", (unsigned int)m_VirtualWords.Count() );
		FOR_EACH_DICT_FAST( m_VirtualWords, i )
		{
			char szWords[512] = { 0 };
			FOR_EACH_VEC( m_VirtualWords[i].m_Words, nWord )
			{
				V_strncat( szWords, "\t\t\t\"", sizeof( szWords ) );
				V_strncat( szWords, m_VirtualWords[i].m_Words[nWord].szWord, sizeof( szWords ) );
				V_strncat( szWords, "\"\n", sizeof( szWords ) );
			}

			Msg( "\t\"%s\"\n\t\tCondition: %i (\"%s\")\n\t\tWords:\n%s\n\n",
				m_VirtualWords.GetElementName( i ),
				m_VirtualWords[i].nConditionType,
				m_VirtualWords[i].pszCondition,
				szWords );
		}

		Msg( "SENTENCES (%u)\n\n", (unsigned int)m_Sentences.Count() );
		FOR_EACH_DICT_FAST( m_Sentences, i )
		{
			char szWords[512] = { 0 };
			char szTmp[64];
			FOR_EACH_VEC( m_Sentences[i].m_Words, nWord )
			{
				if ( m_Sentences[i].m_Words[nWord].nPitch != 100 )
				{
					V_snprintf( szTmp, sizeof( szTmp ), "(p%i) ", m_Sentences[i].m_Words[nWord].nPitch );
					V_strncat( szWords, szTmp, sizeof( szWords ) );
				}
				if ( m_Sentences[i].m_Words[nWord].nVol != 100 )
				{
					V_snprintf( szTmp, sizeof( szTmp ), "(v%i) ", m_Sentences[i].m_Words[nWord].nVol );
					V_strncat( szWords, szTmp, sizeof( szWords ) );
				}
				V_strncat( szWords, "\"", sizeof( szWords ) );
				V_strncat( szWords, m_Sentences[i].m_Words[nWord].pszWord, sizeof( szWords ) );
				V_strncat( szWords, "\" ", sizeof( szWords ) );
			}

			Msg( "\t\"%s\"\n\t\tPrefix: \"%s\"\n\t\tCaption: \"%s\"\n\t\tWords: %s\n\n",
				m_Sentences.GetElementName( i ),
				m_Sentences[i].pszPrefix,
				m_Sentences[i].pszCaption ? m_Sentences[i].pszCaption : "N/A",
				szWords );
		}
	}

	void PrintStrings()
	{
		CUtlVector< const char * > strings( 0, m_Strings.Count() );
		for ( unsigned short i = m_Strings.FirstInorder(); i != m_Strings.InvalidIndex(); i = m_Strings.NextInorder( i ) )
		{
			strings.AddToTail( m_Strings[i] );
		}

		struct _Local
		{
			static int __cdecl F( const char *const *a, const char *const *b ) { return strcmp( *a, *b ); }
		};
		strings.Sort( _Local::F );

		for ( int i = 0; i < strings.Count(); ++i )
		{
			Msg( "  %d (%p) : %s\n", i, (const void *)strings[i], strings[i] );
		}
		Msg( "\nSize:  %d items\n", strings.Count() );
	}

	const ChoreoSentence_t *LookupChoreoSentence( CBaseEntity *pSpeaker, const char *pszSentenceName )
	{
		if ( !pszSentenceName || !pszSentenceName[0] )
			return NULL;
		int idx = m_Sentences.Find( pszSentenceName );
		return ( idx != m_Sentences.InvalidIndex() ) ? &m_Sentences[idx] : NULL;
	}

	void PrecacheVirtualWord( const char *pszWord, const char *pszPrefix, const char *pszSuffix )
	{
		pszWord = RemoveVirtualPrefix( pszWord );

		int idx = m_VirtualWords.Find( pszWord );
		if ( idx != m_VirtualWords.InvalidIndex() )
		{
			FOR_EACH_VEC( m_VirtualWords[idx].m_Words, i2 )
			{
				CBaseEntity::PrecacheScriptSound( UTIL_VarArgs( "%s%s%s", pszPrefix, m_VirtualWords[idx].m_Words[i2].szWord, pszSuffix ) );
			}
			return;
		}

		idx = m_VirtualWordLists.Find( pszWord );
		if ( idx != m_VirtualWordLists.InvalidIndex() )
		{
			FOR_EACH_VEC( m_VirtualWordLists[idx].m_DefaultWordDefinition.m_Words, i2 )
			{
				CBaseEntity::PrecacheScriptSound( UTIL_VarArgs( "%s%s%s", pszPrefix, m_VirtualWordLists[idx].m_DefaultWordDefinition.m_Words[i2].szWord, pszSuffix ) );
			}
			FOR_EACH_DICT( m_VirtualWordLists[idx].m_WordDefinitions, i2 )
			{
				FOR_EACH_VEC( m_VirtualWordLists[idx].m_WordDefinitions[i2].m_Words, i3 )
				{
					CBaseEntity::PrecacheScriptSound( UTIL_VarArgs( "%s%s%s", pszPrefix, m_VirtualWordLists[idx].m_WordDefinitions[i2].m_Words[i3].szWord, pszSuffix ) );
				}
			}
		}
	}

	const VirtualWord_t &ResolveVirtualWordDefinition( CBaseEntity *pSpeaker, const VirtualWordDefinition_t &wordDefinition )
	{
		int nIndex = ResolveVirtualCondition( pSpeaker, wordDefinition.nConditionType, wordDefinition.pszCondition, wordDefinition.m_Words.Count() );
		nIndex = clamp( nIndex, 0, wordDefinition.m_Words.Count() - 1 );
		return wordDefinition.m_Words[nIndex];
	}

	const char *ResolveVirtualWord( CBaseEntity *pSpeaker, const char *pszWord )
	{
		pszWord = RemoveVirtualPrefix( pszWord );

		int idx = m_VirtualWords.Find( pszWord );
		if ( idx != m_VirtualWords.InvalidIndex() && m_VirtualWords[idx].m_Words.Count() > 0 )
		{
			return ResolveVirtualWordDefinition( pSpeaker, m_VirtualWords[idx] ).szWord;
		}

		idx = m_VirtualWordLists.Find( pszWord );
		if ( idx != m_VirtualWordLists.InvalidIndex() )
		{
			AI_CriteriaSet set;
			if ( pSpeaker )
				pSpeaker->ModifyOrAppendCriteria( set );

			int nCriterion = set.FindCriterionIndex( m_VirtualWordLists[idx].pszCriterion );
			if ( nCriterion != -1 )
			{
				const char *pszValue = set.GetValue( nCriterion );
				FOR_EACH_DICT( m_VirtualWordLists[idx].m_WordDefinitions, i2 )
				{
					if ( Matcher_Match( m_VirtualWordLists[idx].m_WordDefinitions.GetElementName( i2 ), pszValue ) )
					{
						return ResolveVirtualWordDefinition( pSpeaker, m_VirtualWordLists[idx].m_WordDefinitions[i2] ).szWord;
					}
				}
			}
			if ( m_VirtualWordLists[idx].m_DefaultWordDefinition.m_Words.Count() > 0 )
			{
				return ResolveVirtualWordDefinition( pSpeaker, m_VirtualWordLists[idx].m_DefaultWordDefinition ).szWord;
			}
		}

		Warning( "ChoreoSentence: Can't find virtual word \"%s\"\n", pszWord );
		return "";
	}

	int ResolveVirtualCondition( CBaseEntity *pSpeaker, int nConditionType, const char *pszCondition, int nWordCount )
	{
		if ( nWordCount <= 0 )
			return 0;

		switch ( nConditionType )
		{
		default:
		case ConditionType_None:
			return RandomInt( 0, nWordCount - 1 );

		case ConditionType_Context:
			if ( pSpeaker && pszCondition && pszCondition[0] )
			{
				const CChoreoEntityContextAccess *pCtx = static_cast< const CChoreoEntityContextAccess * >( pSpeaker );
				int ctxIdx = pCtx->FindContext( pszCondition );
				if ( ctxIdx == -1 )
				{
					FOR_EACH_VEC( m_ContextPrerequisites, i )
					{
						if ( FStrEq( m_ContextPrerequisites[i].pszContextName, pszCondition ) )
						{
							int resolved = ResolveVirtualCondition( pSpeaker, m_ContextPrerequisites[i].nConditionType, m_ContextPrerequisites[i].pszCondition, nWordCount );
							pSpeaker->AddContext( UTIL_VarArgs( "%s:%i", pszCondition, resolved ) );
							break;
						}
					}
					ctxIdx = pCtx->FindContext( pszCondition );
				}

				if ( ctxIdx != -1 )
				{
					const char *pszVal = pCtx->GetContextVal( ctxIdx );
					return clamp( pszVal ? atoi( pszVal ) : 0, 0, nWordCount - 1 );
				}
			}
			return 0;

		case ConditionType_VScript:
			if ( g_pScriptVM && pszCondition && pszCondition[0] )
			{
				g_pScriptVM->SetValue( "_choreo_val", 0 );
				HSCRIPT hScope = pSpeaker ? VScript_GetOrCreateEntityScope( pSpeaker ) : NULL;
				HSCRIPT hScript = g_pScriptVM->CompileScript( UTIL_VarArgs( "_choreo_val = (%s)", pszCondition ) );
				if ( hScript )
				{
					g_pScriptVM->Run( hScript, hScope );
					g_pScriptVM->ReleaseScript( hScript );
				}

				ScriptVariant_t scriptVar;
				int result = 0;
				if ( g_pScriptVM->GetValue( "_choreo_val", &scriptVar ) )
				{
					if ( scriptVar.m_type == FIELD_INTEGER )
						result = scriptVar.m_int;
					else if ( scriptVar.m_type == FIELD_FLOAT )
						result = (int)scriptVar.m_float;
					g_pScriptVM->ReleaseValue( scriptVar );
				}
				g_pScriptVM->ClearValue( "_choreo_val" );

				if ( result < 0 || result >= nWordCount )
				{
					Warning( "ChoreoSentence: script var %i from '%s' out of range [0, %i)\n", result, pszCondition, nWordCount );
					result = 0;
				}
				return result;
			}
			return 0;

		case ConditionType_DistTo:
		case ConditionType_DirTo:
		case ConditionType_GridX:
		case ConditionType_GridY:
			if ( pSpeaker && pszCondition && pszCondition[0] )
			{
				CBaseEntity *pTarget = gEntList.FindEntityByName( NULL, pszCondition, pSpeaker );
				if ( pTarget )
				{
					int val = 0;
					if ( nConditionType == ConditionType_DistTo )
					{
						val = (int)( ( pSpeaker->GetAbsOrigin() - pTarget->GetAbsOrigin() ).Length() / 52.49344f );
					}
					else if ( nConditionType == ConditionType_DirTo )
					{
						Vector vecDir = pTarget->GetAbsOrigin() - pSpeaker->GetAbsOrigin();
						QAngle ang;
						VectorAngles( vecDir, ang );
						val = (int)( AngleNormalizePositive( ang.y ) / ( 360.0f / MAX( 1, nWordCount ) ) );
					}
					else if ( nConditionType == ConditionType_GridX )
					{
						val = abs( (int)( pTarget->GetAbsOrigin().x / 10.0f ) ) % nWordCount;
					}
					else if ( nConditionType == ConditionType_GridY )
					{
						val = abs( (int)( pTarget->GetAbsOrigin().y / 10.0f ) ) % nWordCount;
					}
					return clamp( val, 0, nWordCount - 1 );
				}
			}
			return 0;
		}
	}

	int DeduceCondition( const char *pszCondition, int nNumChars ) const
	{
		if ( !pszCondition || nNumChars <= 0 )
			return ConditionType_None;
		if ( V_strncmp( pszCondition, "context", nNumChars ) == 0 )
			return ConditionType_Context;
		if ( V_strncmp( pszCondition, "vscript", nNumChars ) == 0 )
			return ConditionType_VScript;
		if ( V_strncmp( pszCondition, "dist_to", nNumChars ) == 0 )
			return ConditionType_DistTo;
		if ( V_strncmp( pszCondition, "dir_to", nNumChars ) == 0 )
			return ConditionType_DirTo;
		if ( V_strncmp( pszCondition, "gridx", nNumChars ) == 0 )
			return ConditionType_GridX;
		if ( V_strncmp( pszCondition, "gridy", nNumChars ) == 0 )
			return ConditionType_GridY;
		return ConditionType_None;
	}

	const char *AllocateString( const char *string )
	{
		if ( !string )
			return "";

		int i = m_Strings.Find( string );
		if ( i != m_Strings.InvalidIndex() )
			return m_Strings[i];

		size_t len = Q_strlen( string );
		char *out = new char[len + 1];
		Q_memcpy( out, string, len + 1 );
		return m_Strings[m_Strings.Insert( out )];
	}

	const CUtlDict< ChoreoSentence_t, int > &GetSentences() const { return m_Sentences; }

private:
	CUtlVector< SentenceContextPrerequisite_t > m_ContextPrerequisites;
	CUtlDict< VirtualWordDefinitionList_t, int > m_VirtualWordLists;
	CUtlDict< VirtualWordDefinition_t, int > m_VirtualWords;
	CUtlDict< ChoreoSentence_t, int > m_Sentences;
	CUtlRBTree< const char * > m_Strings;
};

static CChoreoSentenceSystem g_ChoreoSentenceSystem;

CON_COMMAND( choreosentence_reload, "Reloads choreo sentences" )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;
	g_ChoreoSentenceSystem.PurgeSentences();
	g_ChoreoSentenceSystem.LoadChoreoSentenceManifest( "scripts/choreosentences_manifest.txt" );
}

CON_COMMAND( choreosentence_dump, "Prints all loaded choreo sentences" )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;
	g_ChoreoSentenceSystem.PrintEverything();
}

CON_COMMAND( choreosentence_dump_strings, "Prints all strings allocated by choreo sentences" )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;
	g_ChoreoSentenceSystem.PrintStrings();
}

static bool ChoreoStringLessFunc( const CUtlString &lhs, const CUtlString &rhs )
{
	return Q_stricmp( lhs.String(), rhs.String() ) < 0;
}

static int AutoCompleteChoreoSentences( const char *cmdname, CUtlVector< CUtlString > &commands, CUtlRBTree< CUtlString > &symbols, const char *substring, int checklen )
{
	FOR_EACH_DICT_FAST( g_ChoreoSentenceSystem.GetSentences(), i )
	{
		CUtlString sym = g_ChoreoSentenceSystem.GetSentences().GetElementName( i );
		if ( checklen > 0 && Q_strnicmp( sym.String(), substring, checklen ) != 0 )
			continue;

		if ( symbols.Find( sym ) == symbols.InvalidIndex() )
			symbols.Insert( sym );

		if ( symbols.Count() >= COMMAND_COMPLETION_MAXITEMS )
			break;
	}

	for ( unsigned short i = symbols.FirstInorder(); i != symbols.InvalidIndex(); i = symbols.NextInorder( i ) )
	{
		char buf[512];
		Q_snprintf( buf, sizeof( buf ), "%s %s", cmdname, symbols[i].String() );
		Q_strlower( buf );
		commands.AddToTail( CUtlString( buf ) );
	}

	return symbols.Count();
}

class CChoreoSentenceAutoCompletionFunctor : public ICommandCallback, public ICommandCompletionCallback
{
public:
	virtual void CommandCallback( const CCommand &command )
	{
		if ( command.ArgC() != 2 )
		{
			Msg( "Format: choreosentence_play <sentence name>\n" );
			return;
		}

		CBasePlayer *pPlayer = UTIL_GetLocalPlayer();
		if ( pPlayer )
		{
			float flDuration = PlayChoreoSentenceOnEntity( pPlayer, command.Arg( 1 ) );
			if ( flDuration <= 0.0f )
			{
				Warning( "ChoreoSentence: \"%s\" not found or empty.\n", command.Arg( 1 ) );
			}
		}
	}

	virtual int CommandCompletionCallback( const char *partial, CUtlVector< CUtlString > &commands )
	{
		if ( !g_pGameRules )
			return 0;

		const char *cmdname = "choreosentence_play";
		const char *substring = partial;
		if ( Q_strstr( partial, cmdname ) )
		{
			substring = partial + strlen( cmdname );
			while ( *substring == ' ' )
				substring++;
		}

		CUtlRBTree< CUtlString > symbols( 0, 0, ChoreoStringLessFunc );
		return AutoCompleteChoreoSentences( cmdname, commands, symbols, substring, Q_strlen( substring ) );
	}
};

static CChoreoSentenceAutoCompletionFunctor g_ChoreoSentenceAutoComplete;
static ConCommand choreosentence_play( "choreosentence_play", &g_ChoreoSentenceAutoComplete,
	"Plays the specified choreo sentence on the local player", FCVAR_CHEAT, &g_ChoreoSentenceAutoComplete );

//-----------------------------------------------------------------------------
// Public ChoreoSentence API
//-----------------------------------------------------------------------------
const char *ChoreoSentence_t::GetWordString( CBaseEntity *pSpeaker, int i ) const
{
	if ( i < 0 || i >= m_Words.Count() )
		return "";

	const char *pszExtension = "";
	if ( pszPrefix && V_strrchr( pszPrefix, CORRECT_PATH_SEPARATOR ) )
		pszExtension = ".wav";

	if ( m_Words[i].bVirtual )
	{
		const char *pszVirtualWord = g_ChoreoSentenceSystem.ResolveVirtualWord( pSpeaker, m_Words[i].pszWord );
		return UTIL_VarArgs( "%s%s%s", pszPrefix ? pszPrefix : "", pszVirtualWord, pszExtension );
	}

	return UTIL_VarArgs( "%s%s%s", pszPrefix ? pszPrefix : "", m_Words[i].pszWord, pszExtension );
}

void LoadChoreoSentenceFile( const char *pszFile )
{
	g_ChoreoSentenceSystem.LoadChoreoSentenceFile( pszFile );
}

const ChoreoSentence_t *LookupChoreoSentence( CBaseEntity *pSpeaker, const char *pszSentenceName )
{
	return g_ChoreoSentenceSystem.LookupChoreoSentence( pSpeaker, pszSentenceName );
}

void PrecacheChoreoSentence( const ChoreoSentence_t &sentence )
{
	FOR_EACH_VEC( sentence.m_Words, i )
	{
		if ( sentence.m_Words[i].bVirtual )
		{
			const char *pszExtension = "";
			if ( sentence.pszPrefix && V_strrchr( sentence.pszPrefix, CORRECT_PATH_SEPARATOR ) )
				pszExtension = ".wav";

			g_ChoreoSentenceSystem.PrecacheVirtualWord( sentence.m_Words[i].pszWord, sentence.pszPrefix ? sentence.pszPrefix : "", pszExtension );
		}
		else
		{
			CBaseEntity::PrecacheScriptSound( sentence.GetWordString( NULL, i ) );
		}
	}
}

bool ParseChoreoSentence( CBaseEntity *pSpeaker, const char *pszRawSentence, ChoreoSentence_t &sentence )
{
	if ( !pszRawSentence || !pszRawSentence[0] )
		return false;

	char szSentence[256];
	const char *pColon = V_strnchr( pszRawSentence, ':', V_strlen( pszRawSentence ) );
	if ( pColon )
	{
		Q_strncpy( szSentence, pColon + 1, sizeof( szSentence ) );

		char szPathName[MAX_PATH];
		size_t nPrefixLen = MIN( (size_t)( pColon - pszRawSentence ) + 1, sizeof( szPathName ) );
		V_strncpy( szPathName, pszRawSentence, (int)nPrefixLen );
		V_FixSlashes( szPathName );
		sentence.pszPrefix = g_ChoreoSentenceSystem.AllocateString( szPathName );
	}
	else
	{
		Q_strncpy( szSentence, pszRawSentence, sizeof( szSentence ) );
	}

	const char *pSemiColon = V_strnchr( szSentence, ';', sizeof( szSentence ) );
	if ( pSemiColon )
	{
		const char *pszCaption = pSemiColon + 1;
		if ( pszCaption[0] == ' ' )
			pszCaption++;

		sentence.pszCaption = g_ChoreoSentenceSystem.AllocateString( pszCaption );
		szSentence[pSemiColon - szSentence] = '\0';
	}

	return ParseChoreoSentenceContents( pSpeaker, szSentence, sentence );
}

bool ParseChoreoSentenceContents( CBaseEntity *pSpeaker, char *pszSentence, ChoreoSentence_t &sentence )
{
	int nCurVol = 100;
	int nCurPitch = 100;

	char *pszToken = strtok( pszSentence, " " );
	for ( ; pszToken != NULL; pszToken = strtok( NULL, " " ) )
	{
		if ( !pszToken || !*pszToken )
			continue;

		if ( pszToken[0] == '(' )
		{
			pszToken++;
			int nNum = atoi( pszToken + 1 );
			if ( nNum > 0 )
			{
				switch ( pszToken[0] )
				{
				case 'v': nCurVol = nNum; break;
				case 'p': nCurPitch = nNum; break;
				}
				continue;
			}
		}

		int nWord = sentence.m_Words.AddToTail();
		sentence.m_Words[nWord].nVol = nCurVol;
		sentence.m_Words[nWord].nPitch = nCurPitch;
		sentence.m_Words[nWord].bVirtual = IsVirtualWord( pszToken );

		int end = V_strlen( pszToken ) - 1;
		if ( end > 0 && pszToken[end] == ',' )
		{
			int nWord2 = sentence.m_Words.AddToTail();
			sentence.m_Words[nWord2].pszWord = g_ChoreoSentenceSystem.AllocateString( "_comma" );
			sentence.m_Words[nWord2].nVol = nCurVol;
			sentence.m_Words[nWord2].nPitch = nCurPitch;
			pszToken[end] = '\0';
		}
		else if ( end > 0 && pszToken[end] == '.' )
		{
			int nWord2 = sentence.m_Words.AddToTail();
			sentence.m_Words[nWord2].pszWord = g_ChoreoSentenceSystem.AllocateString( "_period" );
			sentence.m_Words[nWord2].nVol = nCurVol;
			sentence.m_Words[nWord2].nPitch = nCurPitch;
			pszToken[end] = '\0';
		}

		sentence.m_Words[nWord].pszWord = g_ChoreoSentenceSystem.AllocateString( pszToken );
	}

	return sentence.m_Words.Count() > 0;
}

float GetChoreoSentenceDuration( CBaseFlex *pSpeaker, const ChoreoSentence_t &sentence )
{
	const char *actormodel = pSpeaker ? STRING( pSpeaker->GetModelName() ) : NULL;
	float flLength = 0.0f;

	FOR_EACH_VEC( sentence.m_Words, i )
	{
		const char *pszWord = sentence.GetWordString( pSpeaker, i );
		if ( !pszWord || !pszWord[0] )
			continue;

		float duration = 0.0f;
		if ( V_stristr( pszWord, ".wav" ) || V_stristr( pszWord, ".mp3" ) )
		{
			duration = enginesound->GetSoundDuration( PSkipSoundChars( pszWord ) );
		}
		else if ( soundemitterbase )
		{
			const char *pszWav = soundemitterbase->GetWavFileForSound( pszWord, actormodel );
			if ( pszWav && pszWav[0] )
				duration = enginesound->GetSoundDuration( PSkipSoundChars( pszWav ) );
		}

		if ( duration > 0.0f )
			flLength += duration;
	}

	return flLength;
}

float PlayChoreoSentenceOnEntity( CBaseEntity *pSpeaker, const char *pszSentenceName )
{
	if ( !pSpeaker || !pszSentenceName || !pszSentenceName[0] )
		return 0.0f;

	const ChoreoSentence_t *pSentence = LookupChoreoSentence( pSpeaker, pszSentenceName );
	if ( !pSentence || pSentence->m_Words.Count() == 0 )
		return 0.0f;

	PrecacheChoreoSentence( *pSentence );

	const char *actormodel = STRING( pSpeaker->GetModelName() );
	float flOffset = 0.0f;
	CReliableBroadcastRecipientFilter filter;

	FOR_EACH_VEC( pSentence->m_Words, i )
	{
		const char *pszWord = pSentence->GetWordString( pSpeaker, i );
		if ( !pszWord || !pszWord[0] )
			continue;

		EmitSound_t params;
		params.m_pSoundName = pszWord;
		params.m_flSoundTime = gpGlobals->curtime + flOffset;
		params.m_nChannel = CHAN_VOICE;
		params.m_flVolume = clamp( pSentence->m_Words[i].nVol / 100.0f, 0.0f, 1.0f );
		params.m_nPitch = clamp( pSentence->m_Words[i].nPitch, 1, 255 );
		params.m_SoundLevel = SNDLVL_TALKING;

		CBaseEntity::EmitSound( filter, pSpeaker->entindex(), params );

		float duration = 0.0f;
		if ( V_stristr( pszWord, ".wav" ) || V_stristr( pszWord, ".mp3" ) )
		{
			duration = enginesound->GetSoundDuration( PSkipSoundChars( pszWord ) );
		}
		else if ( soundemitterbase )
		{
			const char *pszWav = soundemitterbase->GetWavFileForSound( pszWord, actormodel );
			if ( pszWav && pszWav[0] )
				duration = enginesound->GetSoundDuration( PSkipSoundChars( pszWav ) );
		}
		flOffset += MAX( 0.05f, duration );
	}

	return flOffset;
}
