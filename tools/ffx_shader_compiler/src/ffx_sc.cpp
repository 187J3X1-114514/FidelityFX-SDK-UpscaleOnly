// This file is part of the FidelityFX SDK.
//
// Copyright (C) 2024 Advanced Micro Devices, Inc.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

#include "glsl_compiler.h"

static const char* const APP_NAME = "FidelityFX-SC";
static const char* const EXE_NAME = "FidelityFX_SC";
static const char* const APP_VERSION = "1.0.0";

static bool Contains(std::string_view s, std::string_view subS)
{
    return s.find(subS) != std::string_view::npos;
}

static bool StartsWith(std::string_view s, std::string_view subS)
{
    return s.size() >= subS.size() && s.substr(0, subS.size()) == subS;
}

static bool CompilerOptionConsumesNextArg(std::string_view arg)
{
    return arg == "-e" || arg == "-S" || arg == "-I" || arg == "--target-env" || arg == "--client";
}

static std::string Trim(std::string_view value)
{
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string_view::npos)
        return {};

    const auto end = value.find_last_not_of(" \t\r\n");
    return std::string(value.substr(begin, end - begin + 1));
}

static void Split(std::string_view str, std::string_view token, std::vector<std::string>& result)
{
    size_t start = 0;
    while (start <= str.size())
    {
        const size_t index = str.find(token, start);
        if (index == std::string_view::npos)
        {
            result.push_back(Trim(str.substr(start)));
            break;
        }

        result.push_back(Trim(str.substr(start, index - start)));
        start = index + token.size();
    }
}

static bool IsNumeric(std::string_view s)
{
    if (s.empty())
        return false;

    for (const unsigned char c : s)
    {
        if (!std::isdigit(c))
            return false;
    }

    return true;
}

static char ToUpperAscii(char value)
{
    return static_cast<char>(std::toupper(static_cast<unsigned char>(value)));
}

static FILE* OpenFileForWrite(const fs::path& path)
{
    const auto pathString = path.string();
    FILE* fp = std::fopen(pathString.c_str(), "wb");
    if (!fp)
        throw std::runtime_error("Failed to open output file: " + path.generic_string());

    return fp;
}

struct PermutationOption
{
    std::string              definition;
    std::string              definitionUtf8;
    std::vector<std::string> values;
    uint32_t                 numBits = 0;
    bool                     isNumeric = false;
    bool                     foundInShader = false;
};

struct LaunchParameters
{
    std::vector<PermutationOption> permutationOptions;
    std::vector<std::string>       compilerArgs;
    std::string                    outputPath;
    std::string                    inputFile;
    std::string                    shaderName;
    std::string                    compiler;
    std::string                    glslangExe;
    std::string                    deps;
    int                            numThreads = 0;
    bool                           generateReflection = false;
    bool                           embedArguments = false;
    bool                           printArguments = false;
    bool                           disableLogs = false;
    bool                           debugCompile = false;

    static void PrintCommandLineSyntax();
    void        ParseCommandLine(int argCount, const char* const* args);

private:
    static void ParsePermutationOption(PermutationOption& outPermutationOption, std::string_view arg);
    static void ParseString(std::string& outCompilerArg, std::string_view arg);
    static void ParseNumThreads(int& outNumThreads, std::string_view arg);
    static void EnsureOutputPathExistsAndMakeCanonical(std::string& inoutOutputPath);
};

class Application
{
private:
    LaunchParameters                     m_Params;
    std::unique_ptr<ICompiler>           m_Compiler;
    std::deque<Permutation>              m_MacroPermutations;
    std::vector<Permutation>             m_UniquePermutations;
    std::mutex                           m_ReadMutex;
    std::mutex                           m_WriteMutex;
    int                                  m_LastPermutationIndex = 0;
    std::unordered_map<int, int>         m_KeyToIndexMap;
    std::unordered_map<std::string, int> m_HashToIndexMap;
    std::string                          m_ShaderFileName;
    std::string                          m_ShaderName;

public:
    explicit Application(const LaunchParameters& params);
    void Process();

private:
    static fs::path MakeFullPath(const std::string& outputPath, const std::string& fileName);
    void GenerateMacroPermutations(std::deque<Permutation>& permutations);
    void GenerateMacroPermutations(Permutation current, std::deque<Permutation>& permutations, int idx, int curBit);
    void OpenSourceFile();
    void ProcessPermutations();
    void CompilePermutation(Permutation& permutation);
    void WriteShaderBinaryHeader(Permutation& permutation);
    void PrintPermutationArguments(Permutation& permutation);
    void WriteShaderPermutationsHeader();
    void DumpDepfileGCC();
};

void LaunchParameters::PrintCommandLineSyntax()
{
    std::printf("%s %s\n", APP_NAME, APP_VERSION);
    std::printf("Command line syntax:\n");
    std::printf("  %s [Options] <InputFile>\n", EXE_NAME);
    std::printf(
        "Options:\n"
        "<CompilerArgs>\n"
        "  A list of arguments accepted by glslangValidator, separated by spaces.\n"
        "-output=<Path>\n"
        "  Path to where the shader permutations should be output to.\n"
        "-D<Name>\n"
        "  Define a macro that is defined in all shader permutations.\n"
        "-D<Name>={<Value1>, <Value2>, <Value3> ...}\n"
        "  Declare a shader option that will generate permutations with the macro defined using the given values.\n"
        "  Use a '-' to define a permutation where no macro is defined.\n"
        "-num-threads=<Num>\n"
        "  Number of threads to use for generating shaders.\n"
        "-name=<Name>\n"
        "  The name used for prefixing variables in the generated headers.\n"
        "-reflection\n"
        "  Generate header containing reflection data.\n"
        "-embed-arguments\n"
        "  Write the compile arguments used for each permutation into their respective headers.\n"
        "-print-arguments\n"
        "  Print the compile arguments used for each permutation.\n"
        "-disable-logs\n"
        "  Prevent logging of compile warnings and errors.\n"
        "-compiler=<Compiler>\n"
        "  Select the compiler to generate permutations from. Only glslang is supported.\n"
        "-glslangexe=<glslangValidator Path>\n"
        "  Path to the glslangValidator executable to use.\n"
        "-deps=<Format>\n"
        "  Dump depfile which records include file dependencies. Only gcc is supported.\n"
        "-debugcompile\n"
        "  Compile shader with debug information.\n"
        "-debugcmdline\n"
        "  Print all input arguments.\n");
}

void LaunchParameters::ParseCommandLine(int argCount, const char* const* args)
{
    std::string debugOutput = "FidelityFX_SC Output:\n";
    for (int count = 0; count < argCount; ++count)
    {
        if (std::string_view(args[count]) == "-debugcmdline")
            continue;

        debugOutput += args[count];
        debugOutput += " ";
    }
    debugOutput += "\n";

    for (int i = 0; i < argCount; ++i)
    {
        const std::string_view arg(args[i]);

        if (StartsWith(arg, "-D"))
        {
            if (Contains(arg, "{"))
            {
                std::string allPermutationOptionValues;
                for (; i < argCount; ++i)
                {
                    allPermutationOptionValues += args[i];
                    if (Contains(args[i], "}"))
                        break;
                }

                PermutationOption permutationOption;
                ParsePermutationOption(permutationOption, allPermutationOptionValues);
                permutationOptions.push_back(permutationOption);
            }
            else if (arg == "-D" && i + 1 < argCount)
            {
                compilerArgs.emplace_back("-D");
                compilerArgs.emplace_back(args[++i]);
            }
            else
            {
                compilerArgs.emplace_back("-D");
                compilerArgs.emplace_back(std::string(arg.substr(2)));
            }
        }
        else if (StartsWith(arg, "-debugcmdline"))
        {
            std::printf("%s", debugOutput.c_str());
        }
        else if (StartsWith(arg, "-num-threads"))
            ParseNumThreads(numThreads, arg);
        else if (StartsWith(arg, "-output"))
            ParseString(outputPath, arg);
        else if (StartsWith(arg, "-name"))
            ParseString(shaderName, arg);
        else if (StartsWith(arg, "-compiler"))
            ParseString(compiler, arg);
        else if (StartsWith(arg, "-glslangexe"))
            ParseString(glslangExe, arg);
        else if (StartsWith(arg, "-deps"))
            ParseString(deps, arg);
        else if (arg == "-reflection")
            generateReflection = true;
        else if (arg == "-embed-arguments")
            embedArguments = true;
        else if (arg == "-print-arguments")
            printArguments = true;
        else if (arg == "-disable-logs")
            disableLogs = true;
        else if (arg == "-debugcompile")
            debugCompile = true;
        else if (StartsWith(arg, "-dx") || StartsWith(arg, "-d3d"))
            throw std::runtime_error("D3D compiler options are not supported in this GLSL-only build.");
        else if (!arg.empty() && arg[0] == '-')
        {
            compilerArgs.emplace_back(arg);

            if (CompilerOptionConsumesNextArg(arg) && i + 1 < argCount)
                compilerArgs.emplace_back(args[++i]);
        }
        else
        {
            inputFile = std::string(arg);
        }
    }

    EnsureOutputPathExistsAndMakeCanonical(outputPath);
}

void LaunchParameters::EnsureOutputPathExistsAndMakeCanonical(std::string& inoutOutputPath)
{
    if (inoutOutputPath.empty())
        inoutOutputPath = ".";

    fs::path output = fs::absolute(fs::path(inoutOutputPath));
    fs::create_directories(output);
    inoutOutputPath = output.generic_string();
}

void LaunchParameters::ParsePermutationOption(PermutationOption& outPermutationOption, std::string_view arg)
{
    const size_t equalPos = arg.find('=');
    const size_t openBracePos = arg.find('{');
    const size_t closeBracePos = arg.rfind('}');

    if (equalPos == std::string_view::npos || openBracePos == std::string_view::npos || closeBracePos == std::string_view::npos || equalPos <= 2)
        throw std::runtime_error("Invalid permutation option: " + std::string(arg));

    outPermutationOption.definition = std::string(arg.substr(2, equalPos - 2));
    outPermutationOption.definitionUtf8 = outPermutationOption.definition;

    const std::string_view multiOptionSubStr = arg.substr(openBracePos + 1, closeBracePos - openBracePos - 1);
    Split(multiOptionSubStr, ",", outPermutationOption.values);

    if (outPermutationOption.values.empty())
        throw std::runtime_error("Permutation option has no values: " + outPermutationOption.definition);

    const bool allNumeric = std::all_of(outPermutationOption.values.begin(), outPermutationOption.values.end(), [](const std::string& value) {
        return IsNumeric(value);
    });
    const bool anyNumeric = std::any_of(outPermutationOption.values.begin(), outPermutationOption.values.end(), [](const std::string& value) {
        return IsNumeric(value);
    });

    if (!allNumeric && anyNumeric)
        throw std::runtime_error("A shader option cannot mix numeric and string values!");

    outPermutationOption.isNumeric = allNumeric;
    outPermutationOption.numBits = static_cast<uint32_t>(std::ceil(std::log2(static_cast<double>(outPermutationOption.values.size()))));
}

void LaunchParameters::ParseString(std::string& outCompilerArg, std::string_view arg)
{
    const size_t equalPos = arg.find('=');
    if (equalPos == std::string_view::npos)
        throw std::runtime_error("Expected option in the form -option=value: " + std::string(arg));

    outCompilerArg = std::string(arg.substr(equalPos + 1));
}

void LaunchParameters::ParseNumThreads(int& outNumThreads, std::string_view arg)
{
    std::string value;
    ParseString(value, arg);
    outNumThreads = std::stoi(value);
}

Application::Application(const LaunchParameters& params)
    : m_Params(params)
{
}

void Application::Process()
{
    OpenSourceFile();
    GenerateMacroPermutations(m_MacroPermutations);

    const size_t predictedDuplicates = std::count_if(m_MacroPermutations.begin(), m_MacroPermutations.end(), [](const Permutation& p) {
        return p.identicalTo.has_value();
    });
    const size_t totalPermutations = m_MacroPermutations.size();

    if (totalPermutations == 0)
        throw std::runtime_error("No shader permutations requested.");

    if (m_Params.numThreads == 0)
        m_Params.numThreads = static_cast<int>(std::thread::hardware_concurrency());

    if (m_Params.numThreads <= 0)
        m_Params.numThreads = 1;

    const int realPermutationCount = std::max(1, static_cast<int>(totalPermutations - predictedDuplicates));
    m_Params.numThreads = std::min(m_Params.numThreads, realPermutationCount);

    std::printf("%s\n", m_ShaderFileName.c_str());

    std::vector<std::thread> threads;
    for (int i = 0; i < (m_Params.numThreads - 1); i++)
        threads.emplace_back(&Application::ProcessPermutations, this);

    ProcessPermutations();

    for (auto& thread : threads)
        thread.join();

    WriteShaderPermutationsHeader();

    if (m_Params.deps.empty())
    {
    }
    else if (m_Params.deps == "gcc")
    {
        DumpDepfileGCC();
    }
    else
    {
        throw std::runtime_error("Only gcc depfile format is supported.");
    }

    std::printf("%s: Processed %zu shader permutations, found %zu duplicates (%zu found early).\n",
                m_ShaderFileName.c_str(),
                totalPermutations,
                totalPermutations - static_cast<size_t>(m_LastPermutationIndex),
                predictedDuplicates);
}

fs::path Application::MakeFullPath(const std::string& outputPath, const std::string& fileName)
{
    return fs::path(outputPath) / fileName;
}

void Application::GenerateMacroPermutations(std::deque<Permutation>& permutations)
{
    Permutation temp;
    temp.sourcePath = m_Params.inputFile;
    std::stable_partition(m_Params.permutationOptions.begin(), m_Params.permutationOptions.end(), [](const PermutationOption& opt) {
        return opt.foundInShader;
    });
    GenerateMacroPermutations(temp, permutations, 0, 0);
}

void Application::GenerateMacroPermutations(Permutation current, std::deque<Permutation>& permutations, int idx, int curBit)
{
    if (idx == static_cast<int>(m_Params.permutationOptions.size()))
    {
        permutations.push_back(current);
        return;
    }

    const PermutationOption& currentOption = m_Params.permutationOptions[idx];

    for (uint32_t i = 0; i < currentOption.values.size(); i++)
    {
        Permutation temp = current;

        if (!currentOption.foundInShader && !temp.identicalTo.has_value() && i != 0)
            temp.identicalTo = temp.key;

        if (!currentOption.values[i].empty() && currentOption.values[i][0] != '-')
        {
            temp.defines.emplace_back("-D");
            if (currentOption.isNumeric)
                temp.defines.emplace_back(currentOption.definition + "=" + currentOption.values[i]);
            else
                temp.defines.emplace_back(currentOption.values[i]);
        }

        temp.key |= (i << curBit);

        GenerateMacroPermutations(temp, permutations, idx + 1, curBit + static_cast<int>(currentOption.numBits));
    }
}

static bool FindIncludeFilePath(const std::string& includeFile, const std::vector<fs::path>& includeSearchPaths, fs::path& includeFilePath)
{
    const fs::path localPath = includeFile;
    if (fs::exists(localPath))
    {
        includeFilePath = fs::absolute(localPath);
        return true;
    }

    for (const auto& searchPath : includeSearchPaths)
    {
        includeFilePath = fs::absolute(searchPath / localPath);
        if (fs::exists(includeFilePath))
            return true;
    }

    return false;
}

void Application::OpenSourceFile()
{
    if (m_Params.inputFile.empty())
        throw std::runtime_error("No input shader file specified.");

    const fs::path inputPath = fs::path(m_Params.inputFile);
    const std::string extension = inputPath.extension().string();
    if (extension != ".glsl")
        throw std::runtime_error("Only GLSL shader source files are supported.");

    if (!m_Params.compiler.empty() && m_Params.compiler != "glslang")
        throw std::runtime_error("Only glslang is supported in this GLSL-only build.");

    m_ShaderFileName = inputPath.filename().string();
    m_ShaderName = m_Params.shaderName.empty() ? inputPath.stem().string() : m_Params.shaderName;

    m_Compiler = std::make_unique<GLSLCompiler>(
        m_Params.glslangExe,
        m_Params.inputFile,
        m_ShaderName,
        m_ShaderFileName,
        m_Params.outputPath,
        m_Params.disableLogs,
        m_Params.debugCompile);

    std::vector<fs::path> includeSearchPaths{inputPath.parent_path()};
    for (size_t i = 0; i < m_Params.compilerArgs.size(); i++)
    {
        const auto& arg = m_Params.compilerArgs[i];
        if (arg == "-I" && i + 1 < m_Params.compilerArgs.size())
            includeSearchPaths.emplace_back(m_Params.compilerArgs[++i]);
        else if (StartsWith(arg, "-I "))
            includeSearchPaths.emplace_back(arg.substr(3));
        else if (StartsWith(arg, "-I"))
            includeSearchPaths.emplace_back(arg.substr(2));
    }

    if (!m_Params.permutationOptions.empty())
    {
        std::vector<std::string> searchFiles{m_Params.inputFile};
        std::unordered_set<std::string> searchedFiles{};
        size_t numDefsFound = 0;
        while (!searchFiles.empty() && numDefsFound < m_Params.permutationOptions.size())
        {
            auto sourceFilename = searchFiles.back();
            searchFiles.pop_back();
            if (!searchedFiles.emplace(sourceFilename).second)
                continue;

            std::ifstream source{sourceFilename};
            std::string line;
            while (std::getline(source, line))
            {
                const auto startOfLine = line.find_first_not_of(" \t");
                std::string_view trimmedLine = std::string_view(line).substr(startOfLine > line.size() ? 0 : startOfLine);
                if (StartsWith(trimmedLine, "#include"))
                {
                    const auto firstQuote = std::min(trimmedLine.find('"'), trimmedLine.find('<'));
                    const auto lastQuote = std::min(trimmedLine.rfind('"'), trimmedLine.rfind('>'));
                    if (firstQuote != std::string_view::npos && lastQuote != std::string_view::npos && firstQuote < lastQuote)
                    {
                        const auto filename = trimmedLine.substr(firstQuote + 1, lastQuote - firstQuote - 1);

                        fs::path includeFilePath;
                        if (FindIncludeFilePath(std::string(filename), includeSearchPaths, includeFilePath))
                            searchFiles.push_back(includeFilePath.generic_string());
                    }
                }

                for (auto& option : m_Params.permutationOptions)
                {
                    if (!option.foundInShader && Contains(trimmedLine, option.definitionUtf8))
                    {
                        option.foundInShader = true;
                        numDefsFound++;
                    }
                }
            }
        }
    }
    else
    {
        for (auto& option : m_Params.permutationOptions)
            option.foundInShader = true;
    }
}

void Application::ProcessPermutations()
{
    while (true)
    {
        Permutation permutation;

        {
            std::lock_guard<std::mutex> guard(m_ReadMutex);
            if (m_MacroPermutations.empty())
                return;

            permutation = m_MacroPermutations.back();
            m_MacroPermutations.pop_back();
        }

        CompilePermutation(permutation);
    }
}

void Application::CompilePermutation(Permutation& permutation)
{
    if (permutation.identicalTo.has_value())
    {
        std::unique_lock<std::mutex> guard(m_WriteMutex);

        if (auto it = m_KeyToIndexMap.find(*permutation.identicalTo); it != m_KeyToIndexMap.end())
        {
            m_KeyToIndexMap[permutation.key] = it->second;
            return;
        }

        guard.unlock();
        std::lock_guard<std::mutex> readGuard(m_ReadMutex);
        m_MacroPermutations.push_front(permutation);
        return;
    }

    std::vector<std::string> args;
    args.insert(args.end(), permutation.defines.begin(), permutation.defines.end());
    args.insert(args.end(), m_Params.compilerArgs.begin(), m_Params.compilerArgs.end());

    if (m_Params.printArguments)
        PrintPermutationArguments(permutation);

    if (!m_Compiler->Compile(permutation, args, m_WriteMutex))
    {
        std::fprintf(stderr, "failed to compile shader : %s\n", permutation.sourcePath.generic_string().c_str());
        throw std::runtime_error("failed to compile shader: " + permutation.sourcePath.generic_string());
    }

    if (m_Params.generateReflection)
        m_Compiler->ExtractReflectionData(permutation);

    bool shouldWrite = false;

    {
        std::lock_guard<std::mutex> guard(m_WriteMutex);
        if (m_HashToIndexMap.find(permutation.hashDigest) == m_HashToIndexMap.end())
        {
            shouldWrite = true;
            m_HashToIndexMap[permutation.hashDigest] = m_LastPermutationIndex++;
            m_UniquePermutations.push_back(permutation);
            m_UniquePermutations.back().shaderBinary.reset();
        }

        m_KeyToIndexMap[permutation.key] = m_HashToIndexMap[permutation.hashDigest];
    }

    if (shouldWrite)
        WriteShaderBinaryHeader(permutation);

    permutation.shaderBinary.reset();
}

void Application::WriteShaderBinaryHeader(Permutation& permutation)
{
    const std::string permutationName = m_ShaderName + "_" + permutation.hashDigest;
    const fs::path outputPath = MakeFullPath(m_Params.outputPath, permutationName + ".h");

    FILE* fp = OpenFileForWrite(outputPath);

    std::fprintf(fp, "// %s.h.\n", permutationName.c_str());
    std::fprintf(fp, "// Auto generated by FidelityFX-SC.\n\n");

    if (m_Params.embedArguments)
    {
        for (const std::string& arg : m_Params.compilerArgs)
        {
            if (!arg.empty() && arg[0] == '-')
            {
                std::fprintf(fp, "\n// %s", arg.c_str());
                if (arg.size() < 2 || arg[1] != 'D')
                    std::fprintf(fp, " ");
            }
            else
                std::fprintf(fp, "%s", arg.c_str());
        }

        for (const std::string& arg : permutation.defines)
        {
            if (!arg.empty() && arg[0] == '-')
            {
                std::fprintf(fp, "\n// %s", arg.c_str());
                if (arg.size() < 2 || arg[1] != 'D')
                    std::fprintf(fp, " ");
            }
            else
                std::fprintf(fp, "%s", arg.c_str());
        }

        std::fprintf(fp, "\n\n");
    }

    if (m_Params.generateReflection)
        m_Compiler->WriteBinaryHeaderReflectionData(fp, permutation, m_WriteMutex);

    const auto shaderBinarySize = static_cast<int32_t>(permutation.shaderBinary->BufferSize());
    uint8_t* shaderBinary = permutation.shaderBinary->BufferPointer();

    std::fprintf(fp, "static const uint32_t g_%s_size = %d;\n\n", permutationName.c_str(), static_cast<int>(shaderBinarySize));
    std::fprintf(fp, "static const unsigned char g_%s_data[] = {\n", permutationName.c_str());

    for (int32_t i = 0; i < shaderBinarySize; ++i)
        std::fprintf(fp, "0x%02x%s", shaderBinary[i], i == shaderBinarySize - 1 ? "" : ((i + 1) % 16 == 0 ? ",\n" : ","));

    std::fprintf(fp, "\n};\n\n");
    std::fclose(fp);
}

void Application::PrintPermutationArguments(Permutation& permutation)
{
    std::lock_guard<std::mutex> guard(m_WriteMutex);

    std::printf("Permutation Arguments: ");

    if (m_Params.generateReflection)
        std::printf("-reflection ");

    for (const std::string& arg : m_Params.compilerArgs)
    {
        std::printf("%s", arg.c_str());
        if (arg.size() < 2 || arg[1] != 'D')
            std::printf(" ");
    }

    for (const std::string& arg : permutation.defines)
    {
        std::printf("%s", arg.c_str());
        if (arg.size() < 2 || arg[1] != 'D')
            std::printf(" ");
    }

    std::printf("-output=%s\n\n", m_Params.outputPath.c_str());
}

void Application::WriteShaderPermutationsHeader()
{
    if (m_UniquePermutations.empty())
        throw std::runtime_error("No shader permutations generated due to errors!");

    const std::string shaderName = m_ShaderName;
    const fs::path outputPath = MakeFullPath(m_Params.outputPath, m_ShaderName + "_permutations.h");
    FILE* fp = OpenFileForWrite(outputPath);

    for (const Permutation& permutation : m_UniquePermutations)
        std::fprintf(fp, "#include \"%s\"\n", permutation.headerFileName.c_str());

    std::fprintf(fp, "\n");

    for (const PermutationOption& option : m_Params.permutationOptions)
    {
        if (!option.isNumeric)
        {
            std::string enumName = option.definition;
            std::fprintf(fp, "typedef enum %s {\n", enumName.c_str());

            std::string enumNameUpper = enumName;
            std::transform(enumNameUpper.begin(), enumNameUpper.end(), enumNameUpper.begin(), ToUpperAscii);

            for (size_t j = 0; j < option.values.size(); j++)
            {
                std::string valueString = option.values[j];
                std::transform(valueString.begin(), valueString.end(), valueString.begin(), ToUpperAscii);
                valueString = "OPT_" + enumNameUpper + "_" + valueString + " = " + std::to_string(j);

                std::fprintf(fp, "    %s%s\n", valueString.c_str(), j == option.values.size() - 1 ? "" : ",");
            }

            std::fprintf(fp, "} %s;\n\n", enumName.c_str());
        }
    }

    const std::string unionName = shaderName + "_PermutationKey";
    std::fprintf(fp, "typedef union %s {\n", unionName.c_str());
    std::fprintf(fp, "    struct {\n");

    for (const PermutationOption& option : m_Params.permutationOptions)
        std::fprintf(fp, "        uint32_t %s : %i;\n", option.definition.c_str(), option.numBits);

    std::fprintf(fp, "    };\n");
    std::fprintf(fp, "    uint32_t index;\n");
    std::fprintf(fp, "} %s;\n\n", unionName.c_str());

    std::fprintf(fp, "typedef struct %s_PermutationInfo {\n", shaderName.c_str());
    std::fprintf(fp, "    const uint32_t       blobSize;\n");
    std::fprintf(fp, "    const unsigned char* blobData;\n\n");

    if (m_Params.generateReflection)
        m_Compiler->WritePermutationHeaderReflectionStructMembers(fp);

    std::fprintf(fp, "} %s_PermutationInfo;\n\n", shaderName.c_str());

    uint32_t usedBits = 0;
    for (const auto& option : m_Params.permutationOptions)
        usedBits += option.numBits;

    const uint32_t totalPossiblePermutations = usedBits >= 32 ? 0xffffffffu : (1u << usedBits);

    std::fprintf(fp, "static const uint32_t g_%s_IndirectionTable[] = {\n", shaderName.c_str());
    for (uint32_t i = 0; i < totalPossiblePermutations; i++)
        std::fprintf(fp, "    %i,\n", m_KeyToIndexMap.find(i) == m_KeyToIndexMap.end() ? 0 : m_KeyToIndexMap[i]);
    std::fprintf(fp, "};\n\n");

    std::fprintf(fp, "static const %s_PermutationInfo g_%s_PermutationInfo[] = {\n", shaderName.c_str(), shaderName.c_str());
    for (const Permutation& permutation : m_UniquePermutations)
    {
        const std::string permutationName = shaderName + "_" + permutation.hashDigest;
        std::fprintf(fp, "    { g_%s_size, g_%s_data, ", permutationName.c_str(), permutationName.c_str());

        if (m_Params.generateReflection)
            m_Compiler->WritePermutationHeaderReflectionData(fp, permutation);

        std::fprintf(fp, "},\n");
    }
    std::fprintf(fp, "};\n\n");

    std::fclose(fp);
}

void Application::DumpDepfileGCC()
{
    if (m_UniquePermutations.empty())
        throw std::runtime_error("No shader permutations generated due to errors!");

    std::unordered_set<std::string> totalDependencies;
    for (const auto& permutation : m_UniquePermutations)
        totalDependencies.insert(permutation.dependencies.begin(), permutation.dependencies.end());

    const fs::path outputFilename = fs::absolute(MakeFullPath(m_Params.outputPath, m_ShaderName + "_permutations.h"));
    const fs::path depfilePath = outputFilename.string() + ".d";

    FILE* fp = OpenFileForWrite(depfilePath);

    std::fprintf(fp, "%s:", outputFilename.generic_string().c_str());
    for (const auto& dependency : totalDependencies)
        std::fprintf(fp, " %s", dependency.c_str());

    std::fclose(fp);
}

int main(int argc, char** argv)
{
    try
    {
        if (argc <= 1)
        {
            LaunchParameters::PrintCommandLineSyntax();
            return 1;
        }

        LaunchParameters params;
        params.ParseCommandLine(argc - 1, argv + 1);

        Application app(params);
        app.Process();

        return 0;
    }
    catch (const std::exception& ex)
    {
        std::fprintf(stderr, "ffx_sc failed: %s\n", ex.what());
        std::fflush(stderr);
        return -1;
    }
}
