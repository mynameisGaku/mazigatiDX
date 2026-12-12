// SPDX-License-Identifier: MIT
#include "BuiltinCommandHelpers.h"

#include "Library/Core/Interfaces/Profiler/IProfiler.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Profiler/ProfilerExport.h"
#include "Library/Platform/System/FileSystem.h"

// 組み込みのコマンド: プロファイラー
void NConsole::NBuiltin::RegisterProfilerCommands( FConsoleRegistry& Registry )
{
	const auto Add = [&Registry]( const char* Name, const char* Description, auto&& Function, const TArray<FConsoleArgSpec>& Args, const char* Category )
	{
		AddCommand( Registry, Name, Description, Forward<decltype( Function )>( Function ), Args, Category );
	};

	Add( "profiler", "Turn the profiler on or off, or show whether it is recording",
		 []( FConsoleContext& Context, TOptional<bool> On )
		 {
			 IProfiler* Profiler = GetAppSubsystem<IProfiler>();
			 if ( Profiler == nullptr )
			 {
				 return false;
			 }
			 if ( On.IsSet() )
			 {
				 Profiler->SetEnabled( On.GetValue() );
			 }
			 Context.Print( Profiler->IsEnabled() ? "profiler: recording" : "profiler: off" );
			 return true;
		 },
		 { { "on", "true to start recording, false to stop. Without it, shows the state." } }, CategoryProfiler );
}

// 指定したレジストリにプロファイラーの記録・集計・保存コマンドを追加する。
void NConsole::NBuiltin::RegisterProfilerDataCommands( FConsoleRegistry& Registry )
{
	const auto Add = [&Registry]( const char* Name, const char* Description, auto&& Function, const TArray<FConsoleArgSpec>& Args, const char* Category )
	{
		AddCommand( Registry, Name, Description, Forward<decltype( Function )>( Function ), Args, Category );
	};

	Add( "profiler.capture", "Record a number of frames, then stop",
		 []( FConsoleContext& Context, int32 Frames )
		 {
			 IProfiler* Profiler = GetAppSubsystem<IProfiler>();
			 if ( Profiler == nullptr )
			 {
				 return false;
			 }
			 if ( Frames < 1 )
			 {
				 Context.Error( "frames must be 1 or more" );
				 return false;
			 }
			 Profiler->CaptureFrames( Frames );
			 Context.Print( FString::Printf( "recording %d frame(s)", Frames ) );
			 return true;
		 },
		 { { "frames", "How many frames to record." } }, CategoryProfiler );

	Add( "profiler.clear", "Throw away the recorded profiler frames",
		 []( FConsoleContext& Context )
		 {
			 IProfiler* Profiler = GetAppSubsystem<IProfiler>();
			 if ( Profiler == nullptr )
			 {
				 return false;
			 }
			 Profiler->Clear();
			 Context.Print( "cleared" );
			 return true;
		 },
		 {}, CategoryProfiler );

	Add( "profiler.stats", "Show how much the profiler has recorded",
		 []()
		 {
			 IProfiler* Profiler = GetAppSubsystem<IProfiler>();
			 if ( Profiler == nullptr )
			 {
				 return FString( NotRunning );
			 }
			 return FString::Printf( "%s, %d frame(s), %lld sample(s), %s stored (limit %d MB%s), overhead ~%.0f ns per sample", Profiler->IsEnabled() ? "recording" : "off", Profiler->GetNumFrames(),
									 static_cast<long long>( Profiler->GetNumStoredSamples() ), *FormatBytes( Profiler->GetStoredBytes() ), Profiler->GetMemoryLimitMB(), Profiler->IsMemoryLimitReached() ? ", REACHED" : "",
									 Profiler->GetOverheadNsPerSample() );
		 },
		 {}, CategoryProfiler );

	Add( "profiler.save", "Save the recorded frames as a Chrome trace (open it at ui.perfetto.dev)",
		 []( FConsoleContext& Context, TOptional<FString> Path )
		 {
			 IProfiler* Profiler = GetAppSubsystem<IProfiler>();
			 if ( Profiler == nullptr )
			 {
				 return false;
			 }
			 if ( Profiler->GetNumFrames() == 0 )
			 {
				 Context.Error( "nothing is recorded (use 'profiler on' first)" );
				 return false;
			 }
			 FString Target = Path.IsSet() && !Path.GetValue().IsEmpty() ? Path.GetValue() : NProfilerExport::MakeDefaultTracePath();
			 Target = Target.Replace( "\\", "/" );
			 const int32 Slash = Target.FindLast( "/" );
			 if ( Slash > 0 )
			 {
				 NFileSystem::EnsureDirectory( Target.Left( Slash ) );
			 }
			 if ( !NProfilerExport::WriteChromeTrace( *Profiler, 0, -1, Target ) )
			 {
				 Context.Error( "could not write " + Target );
				 return false;
			 }
			 Context.Print( "saved " + Target );
			 return true;
		 },
		 { { "path", "Output .json file. Default: Saved/Profiler/<project>_<date and time>.json" } }, CategoryProfiler );
}
