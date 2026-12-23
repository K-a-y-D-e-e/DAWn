AI-Driven DAW (Work in Progress)

A custom, FL Studio-inspired Digital Audio Workstation (DAW) built in C++ (Tracktion Engine & JUCE) paired with an AI Beat Co-Producer (Python / FastAPI). Designed for commercial song production-combining manual step-sequencing, piano-roll editing, and VST3 plugin hosting with generative AI beat-making and reference-track groove extraction.

+---------------------------------------------------------------+

|                  C++ / JUCE Desktop Application               |
|  +-----------------------+   +-----------------------------+  |
|  |   FL-Style Custom UI  |   |   Tracktion Audio Engine    |  |
|  | - 16-Step Sequencer   |   | - Lock-Free Audio Thread    |  |
|  | - Piano Roll & Mixer  |   | - VST3 Plugin Hosting       |  |
|  | - AI Co-Producer Bar  |   | - 24-bit/48kHz WAV Export   |  |
|  +-----------+-----------+   +--------------+--------------+  |
+--------------|------------------------------|-----------------+

               | Local JSON / HTTP IPC        |
+--------------v------------------------------v-----------------+

|               Python 3.11 AI Microservice (FastAPI)           |
|  +-----------------------+   +-----------------------------+  |
|  |     Text-to-Beat      |   |  Reference Track Analyzer   |  |
|  | - Structured MIDI     |   | - Stem Splitting (Demucs)   |  |
|  | - Velocity & Swing    |   | - BPM, Key & Chord Extract  |  |
|  +-----------------------+   +-----------------------------+  |
+---------------------------------------------------------------+


System Architecture

Show Code
Download diagram SVG

Key Engineering Highlights

 Real-Time Audio Safety: Built on Tracktion Engine and JUCE, isolating deterministic C++ audio callbacks from background AI inference.
 100% Copyright-Clean AI Workflow: Rather than generating raw audio artifacts, the AI generates editable, humanized MIDI patterns (velocity curves, micro-timing swing, 808 pitch glides) routed through licensed VST3 instruments and royalty-free samples.
 Multi-Agent AI Development Workflow: Architected using a dual-agent pipeline-leveraging high-level LLM reasoning for DSP/music-theory specifications (SPEC.md) and local terminal execution (Claude Code) for incremental C++ and Python implementation.

Development Roadmap

 [x] Milestone 0: Repository setup, Tracktion Engine & JUCE submodule integration, and agent architecture (AGENTS.md / CLAUDE.md).
 [ ] Milestone 1: CMake/MSVC build pipeline and dark-themed JUCE host window connected to tracktion::Engine.
 [ ] Milestone 2: FL-style 16-step Channel Rack sequencer, sample loader, and transport controls.
 [ ] Milestone 3: Interactive Piano Roll, multi-track Mixer, third-party VST3 hosting, and 24-bit WAV/stem export.
 [ ] Milestone 4: Python FastAPI AI Co-Producer (Text-to-Beat MIDI generation & reference audio groove/chord extraction).

Local Build Setup (Windows)


Prerequisites

 Windows 10/11 with Visual Studio 2022 ("Desktop development with C++")
 CMake (3.22+)
 Python 3.11 (for the ai_backend/ service)

Clone & Build

bash
git clone --recursive https://github.com/YOUR_USERNAME/ai-driven-daw.git
cd ai-driven-daw
cmake -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
Use code with caution.

License

This project incorporates Tracktion Engine and JUCE (GPLv3). All musical compositions, MIDI arrangements, and audio stems rendered using this software remain 100% the intellectual property of their creator.
