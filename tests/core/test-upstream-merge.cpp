// license:GPLv3+

// Regression tests for the merge of upstream vpinball/vpinball master (60138bc76) into this fork.
//
// Upstream 60138bc76 changed WinEditor::ApplyWindowTitle() to redraw only the non-client caption, while this
// fork builds the editor title from the table file name and the fork version. The merge has to keep both.
// Upstream also added a MeshUtils fallback for slightly self-intersecting outlines (#4634) and throttled
// MediaPlayer decoder error logging (#4853).
//
// Define VPX_MERGE_TEST_STANDALONE to build this file on its own (without the VPX precompiled header), e.g.:
//   g++ -std=c++20 -Wall -Wextra -Werror -DVPX_MERGE_TEST_STANDALONE -DDOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
//       -Isrc -Isrc/core -Ithird-party/include tests/core/test-upstream-merge.cpp src/utils/ForkVersionDisplay.cpp

#if defined(VPX_MERGE_TEST_STANDALONE)
   #include <algorithm>
   #include <cmath>
   #include <cstdint>
   #include <vector>
   using std::vector;
   using std::min;
   using std::max;
   #ifndef __forceinline
      #define __forceinline inline
   #endif
   constexpr inline bool infNaN(const float a)
   {
      const std::uint32_t bits = __builtin_bit_cast(std::uint32_t, a);
      return (bits & 0x7F800000u) == 0x7F800000u;
   }
   struct Vertex3D_NoTex2 { float x, y, z, nx, ny, nz, tu, tv; };
   #include "math/vector.h"
   #include "math/MeshUtils.h"
#else
   #include "core/stdafx.h"
   #include "../vpx-test.h"
   #include "math/MeshUtils.h"
#endif

#include "utils/ForkVersionDisplay.h"

#include "doctest.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{

// Normalizes CRLF so source checks work on Windows checkouts too.
std::string NormalizeNewlines(std::string s)
{
   s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
   return s;
}

std::string ReadFileOrEmpty(const std::filesystem::path& path)
{
   std::ifstream in(path, std::ios::binary);
   if (!in)
      return {};
   std::ostringstream ss;
   ss << in.rdbuf();
   return ss.str();
}

// Finds the repository root by walking up from the working directory and from this source file.
std::filesystem::path FindRepoRoot()
{
   std::vector<std::filesystem::path> starts;
   std::error_code ec;
   starts.push_back(std::filesystem::current_path(ec));
   starts.push_back(std::filesystem::path(__FILE__).parent_path());
   for (const std::filesystem::path& start : starts)
   {
      std::filesystem::path dir = start;
      for (int depth = 0; depth < 8 && !dir.empty(); ++depth)
      {
         if (std::filesystem::exists(dir / "src" / "ui" / "win" / "WinEditor.cpp", ec))
            return dir;
         const std::filesystem::path parent = dir.parent_path();
         if (parent == dir)
            break;
         dir = parent;
      }
   }
   return {};
}

std::string ReadRepoFile(const std::string& relative)
{
   const std::filesystem::path root = FindRepoRoot();
   REQUIRE_MESSAGE(!root.empty(), "repository root not found");
   const std::string text = NormalizeNewlines(ReadFileOrEmpty(root / relative));
   REQUIRE_MESSAGE(!text.empty(), "unable to read " << relative);
   return text;
}

// Returns the text of the function whose definition starts with signature, up to the closing brace in column 0.
std::string FunctionBody(const std::string& source, std::string_view signature)
{
   const std::size_t start = source.find(signature);
   if (start == std::string::npos)
      return {};
   const std::size_t end = source.find("\n}", start);
   if (end == std::string::npos)
      return source.substr(start);
   return source.substr(start, end - start + 2);
}

std::size_t CountOccurrences(std::string_view text, std::string_view needle)
{
   std::size_t count = 0;
   for (std::size_t pos = text.find(needle); pos != std::string_view::npos; pos = text.find(needle, pos + needle.size()))
      ++count;
   return count;
}

std::vector<RenderVertex> MakeVertices(const std::vector<Vertex2D>& outline)
{
   std::vector<RenderVertex> vertices(outline.size());
   for (std::size_t i = 0; i < outline.size(); ++i)
   {
      vertices[i].x = outline[i].x;
      vertices[i].y = outline[i].y;
   }
   return vertices;
}

std::vector<unsigned int> IdentityIndices(std::size_t n)
{
   std::vector<unsigned int> idx(n);
   for (std::size_t i = 0; i < n; ++i)
      idx[i] = static_cast<unsigned int>(i);
   return idx;
}

double TriangleArea(const RenderVertex& a, const RenderVertex& b, const RenderVertex& c)
{
   return 0.5 * std::fabs(static_cast<double>(b.x - a.x) * (c.y - a.y) - static_cast<double>(c.x - a.x) * (b.y - a.y));
}

double TriangulatedArea(const std::vector<RenderVertex>& vertices, const std::vector<unsigned int>& tris)
{
   double area = 0.;
   for (std::size_t i = 0; i + 2 < tris.size(); i += 3)
      area += TriangleArea(vertices[tris[i]], vertices[tris[i + 1]], vertices[tris[i + 2]]);
   return area;
}

bool AllIndicesInRange(const std::vector<unsigned int>& tris, std::size_t n)
{
   for (const unsigned int i : tris)
      if (i >= n)
         return false;
   return true;
}

} // namespace

TEST_CASE("Upstream merge 60138bc76: WinEditor keeps the fork title and the caption-only redraw")
{
   const std::string editor = ReadRepoFile("src/ui/win/WinEditor.cpp");

   SUBCASE("Title text still comes from the fork version helpers")
   {
      CHECK(editor.find("#include \"utils/ForkVersionDisplay.h\"") != std::string::npos);
      const std::string body = FunctionBody(editor, "string WinEditor::GetWindowTitleText()");
      REQUIRE_FALSE(body.empty());
      CHECK(body.find("VPX::GetDocumentWindowTitle(table->GetFileDisplayName(), table->GetDirtyState() > SaveDirtyState::Clean, appName.m_szbuffer)") != std::string::npos);
      CHECK(body.find("return VPX::GetWindowTitle(appName.m_szbuffer);") != std::string::npos);
      // The upstream title (document + plain app name, no fork version) must not come back.
      CHECK(body.find("title = documentTitle") == std::string::npos);
      CHECK(editor.find("SetWindowText(VPX::GetWindowTitle(LocalString(IDS_PROJNAME).m_szbuffer).c_str());") != std::string::npos);
   }

   SUBCASE("ApplyWindowTitle redraws only the non-client caption (upstream #4855)")
   {
      const std::string body = FunctionBody(editor, "void WinEditor::ApplyWindowTitle()");
      REQUIRE_FALSE(body.empty());
      CHECK(body.find("MakeWString(GetWindowTitleText())") != std::string::npos);
      CHECK(body.find("::DefWindowProcW(hwnd, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(title.c_str()));") != std::string::npos);
      CHECK(body.find("::CombineRgn(nonClient, nonClient, clientRgn, RGN_DIFF);") != std::string::npos);
      CHECK(body.find("::RedrawWindow(hwnd, nullptr, nonClient, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOCHILDREN);") != std::string::npos);
      CHECK(body.find("::DeleteObject(clientRgn);") != std::string::npos);
      CHECK(body.find("::DeleteObject(nonClient);") != std::string::npos);
      // The old full-frame redraw painted over the docked panels and must stay gone.
      CHECK(body.find("RedrawWindow(RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW)") == std::string::npos);
      CHECK(CountOccurrences(body, "::RedrawWindow(") == 1);
      // Regions are created before they are combined and released after the redraw.
      const std::size_t create = body.find("::CreateRectRgnIndirect(&wnd)");
      const std::size_t combine = body.find("::CombineRgn(");
      const std::size_t redraw = body.find("::RedrawWindow(");
      const std::size_t release = body.find("::DeleteObject(nonClient)");
      REQUIRE(create != std::string::npos);
      CHECK(create < combine);
      CHECK(combine < redraw);
      CHECK(redraw < release);
   }
}

TEST_CASE("Upstream merge 60138bc76: fork document titles keep the table name and fork version")
{
   CHECK(VPX::FormatDocumentWindowTitle("table.vpx", false, "Visual Pinball X", "v10.9.0-nh.15", 0, "") == "table.vpx - Visual Pinball X v10.9.0-nh.15");
   CHECK(VPX::FormatDocumentWindowTitle("table.vpx", true, "Visual Pinball X", "v10.9.0-nh.15", 0, "") == "table.vpx* - Visual Pinball X v10.9.0-nh.15");
   CHECK(VPX::FormatWindowTitle("Visual Pinball X", "v10.9.0-nh.15", 0, "") == "Visual Pinball X v10.9.0-nh.15");
   CHECK(VPX::FormatDocumentWindowTitle("My Table.vpx", true, "Visual Pinball X", "v10.9.0-nh.15", 0, "") == "My Table.vpx* - Visual Pinball X v10.9.0-nh.15");
   CHECK(VPX::FormatDocumentWindowTitle("", false, "Visual Pinball X", "v10.9.0-nh.15", 0, "") == "Visual Pinball X v10.9.0-nh.15");

   // Whatever the compiled fork tag is, the editor title ends with it exactly once.
   const std::string version = VPX::GetForkVersionShort();
   REQUIRE_FALSE(version.empty());
   const std::string title = VPX::GetDocumentWindowTitle("table.vpx", true, "Visual Pinball X");
   CHECK(title.starts_with("table.vpx* - Visual Pinball X "));
   CHECK(title.ends_with(version));
   CHECK(CountOccurrences(title, version) == 1);
}

TEST_CASE("Upstream merge 60138bc76: PolygonToTriangles fallback for self-intersecting outlines")
{
   SUBCASE("Wall outline whose slit slightly self-intersects (#4634)")
   {
      const std::vector<Vertex2D> outline = {
         { 837.170837f, 1731.70386f }, { 530.070618f, 1936.72644f }, { 480.116302f, 1962.79309f }, { 440.468018f, 1965.86328f },
         { 386.990173f, 1961.76025f }, { 345.816315f, 1945.06323f }, { 31.6169052f, 1737.1377f }, { 0.478819281f, 1735.55591f },
         { 0.548812032f, 1754.78931f }, { 1.94970286f, 2115.46826f }, { 951.9422f, 2117.1084f }, { 950.756592f, 2010.56641f },
         { 915.283081f, 2010.26233f }, { 914.686707f, 2040.23499f }, { 909.688477f, 2049.85278f }, { 896.307068f, 2049.52783f },
         { 890.33429f, 2041.00525f }, { 890.285217f, 2010.33838f }, { 893.156433f, 1956.65344f }, { 901.198181f, 1950.76501f },
         { 909.3302f, 1953.51306f }, { 914.171448f, 1959.25366f }, { 915.328918f, 2010.50012f }, { 950.690369f, 2010.62317f },
         { 949.835754f, 1937.92749f }, { 871.665161f, 1937.97083f }, { 870.515747f, 1747.74194f }, { 869.307129f, 1731.0127f },
      };
      const std::vector<RenderVertex> vertices = MakeVertices(outline);
      for (const bool bothWindings : { false, true })
      {
         std::vector<unsigned int> pvpoly = IdentityIndices(vertices.size());
         std::vector<unsigned int> tris;
         PolygonToTriangles(vertices, pvpoly, tris, bothWindings);
         CHECK(tris.size() == (vertices.size() - 2) * 3);
         CHECK(AllIndicesInRange(tris, vertices.size()));
      }
   }

   SUBCASE("Simple convex and concave outlines are unchanged by the fallback")
   {
      const std::vector<Vertex2D> square = { { 0.f, 0.f }, { 10.f, 0.f }, { 10.f, 10.f }, { 0.f, 10.f } };
      const std::vector<RenderVertex> sq = MakeVertices(square);
      std::vector<unsigned int> pvpoly = IdentityIndices(sq.size());
      std::vector<unsigned int> tris;
      PolygonToTriangles(sq, pvpoly, tris, false);
      CHECK(tris.size() == 2 * 3);
      CHECK(TriangulatedArea(sq, tris) == doctest::Approx(100.));

      // Clockwise square, both winding orders supported
      const std::vector<Vertex2D> cw = { { 0.f, 0.f }, { 0.f, 10.f }, { 10.f, 10.f }, { 10.f, 0.f } };
      const std::vector<RenderVertex> cwv = MakeVertices(cw);
      pvpoly = IdentityIndices(cwv.size());
      tris.clear();
      PolygonToTriangles(cwv, pvpoly, tris, true);
      CHECK(tris.size() == 2 * 3);
      CHECK(TriangulatedArea(cwv, tris) == doctest::Approx(100.));

      // Concave arrow / L shapes
      const std::vector<Vertex2D> ell = { { 0.f, 0.f }, { 20.f, 0.f }, { 20.f, 5.f }, { 5.f, 5.f }, { 5.f, 20.f }, { 0.f, 20.f } };
      const std::vector<RenderVertex> lv = MakeVertices(ell);
      pvpoly = IdentityIndices(lv.size());
      tris.clear();
      PolygonToTriangles(lv, pvpoly, tris, false);
      CHECK(tris.size() == (lv.size() - 2) * 3);
      CHECK(AllIndicesInRange(tris, lv.size()));

      const std::vector<Vertex2D> arrow = { { 0.f, 0.f }, { 10.f, 5.f }, { 0.f, 10.f }, { 3.f, 5.f } };
      const std::vector<RenderVertex> av = MakeVertices(arrow);
      pvpoly = IdentityIndices(av.size());
      tris.clear();
      PolygonToTriangles(av, pvpoly, tris, false);
      CHECK(tris.size() == (av.size() - 2) * 3);
   }

   SUBCASE("Triangle and degenerate inputs")
   {
      const std::vector<Vertex2D> tri = { { 0.f, 0.f }, { 4.f, 0.f }, { 0.f, 3.f } };
      const std::vector<RenderVertex> tv = MakeVertices(tri);
      std::vector<unsigned int> pvpoly = IdentityIndices(tv.size());
      std::vector<unsigned int> tris;
      PolygonToTriangles(tv, pvpoly, tris, false);
      CHECK(tris.size() == 3);
      CHECK(TriangulatedArea(tv, tris) == doctest::Approx(6.));

      for (std::size_t n = 0; n < 3; ++n)
      {
         std::vector<RenderVertex> small(n);
         for (std::size_t i = 0; i < n; ++i)
         {
            small[i].x = static_cast<float>(i);
            small[i].y = 0.f;
         }
         pvpoly = IdentityIndices(n);
         tris.clear();
         PolygonToTriangles(small, pvpoly, tris, false);
         CHECK(tris.empty());
      }
   }

   SUBCASE("Fallback source keeps both the convex-vertex and flipped-winding paths")
   {
      const std::string mesh = ReadRepoFile("src/math/MeshUtils.h");
      CHECK(mesh.find("if (GetDot(&rgv[a], &rgv[b], &rgv[c]) >= 0)") != std::string::npos);
      CHECK(mesh.find("clip the first corner with flipped winding") != std::string::npos);
   }
}

TEST_CASE("Upstream merge 60138bc76: MediaPlayer throttles decoder errors and handles EAGAIN (#4853)")
{
   const std::string player = ReadRepoFile("src/media/MediaPlayer.cpp");
   const std::string header = ReadRepoFile("src/media/MediaPlayer.h");

   const std::string body = FunctionBody(player, "void MediaPlayer::SendPacket(");
   REQUIRE_FALSE(body.empty());
   CHECK(body.find("if (ret == AVERROR(EAGAIN))") != std::string::npos);
   CHECK(body.find("ReceiveAlphaFrames();") != std::string::npos);
   CHECK(body.find("ReceiveFrames(codecContext);") != std::string::npos);
   CHECK(CountOccurrences(body, "_avcodec_send_packet(codecContext, packet)") == 2);
   CHECK(body.find("if (ret >= 0)") != std::string::npos);
   CHECK(body.find("m_sendErrors++;") != std::string::npos);
   CHECK(body.find("if (m_sendErrors <= 3 || (m_sendErrors & (m_sendErrors - 1)) == 0)") != std::string::npos);

   // Every packet submission goes through SendPacket, including the alpha stream.
   CHECK(player.find("SendPacket(m_alphaContext, alphaPacket);") != std::string::npos);
   CHECK(player.find("SendPacket(codecContext, m_packet);") != std::string::npos);
   // Only SendPacket submits packets; the remaining direct calls flush the decoders with a null packet.
   CHECK(CountOccurrences(player, "_avcodec_send_packet(codecContext, packet)") == 2);
   CHECK(player.find(R"(MediaPlayer: unable to send packet")") == std::string::npos);
   for (const char* flush : { "m_libAV._avcodec_send_packet(m_videoContext, nullptr);", "m_libAV._avcodec_send_packet(m_audioContext, nullptr);", "m_libAV._avcodec_send_packet(m_alphaContext, nullptr);" })
      CHECK(player.find(flush) != std::string::npos);
   CHECK(header.find("void SendPacket(AVCodecContext* codecContext, const AVPacket* packet);") != std::string::npos);
   CHECK(header.find("unsigned int m_sendErrors = 0;") != std::string::npos);

   SUBCASE("Throttle rule logs the first 3 errors, then only powers of two")
   {
      // Mirrors the condition kept in SendPacket above.
      std::vector<unsigned int> logged;
      for (unsigned int errors = 1; errors <= 64; ++errors)
         if (errors <= 3 || (errors & (errors - 1)) == 0)
            logged.push_back(errors);
      const std::vector<unsigned int> expected = { 1, 2, 3, 4, 8, 16, 32, 64 };
      CHECK(logged == expected);
   }
}

TEST_CASE("Upstream merge 60138bc76: PinMAME update and warning fix came in")
{
   const std::string config = ReadRepoFile("platforms/config.sh");
   CHECK(config.find("PINMAME_SHA=1c95b352357629060b383d5d2cf4d1b288efe083") != std::string::npos);
   CHECK(config.find("PINMAME_SHA=9ea4a9964761fc6f731044c95b551c6ac06e1c7a") == std::string::npos);

   const std::string capture = ReadRepoFile("src/core/CaptureSpec.cpp");
   CHECK(capture.find("if (!playfieldViewMode.empty() && playfieldViewMode != \"default\"s && playfieldViewMode != \"system\"s)\n      {\n") != std::string::npos);
}

TEST_CASE("Upstream merge e1e5aeae: AO shader comments use the corrected wording")
{
   struct ShaderExpectation
   {
      const char* path;
      std::size_t corrected;
   };
   const ShaderExpectation shaders[] = {
      { "src/shaders/bgfx/fs_pp_ao.sc", 1 },
      { "src/shaders/bgfx/fs_pp_ao_display.sc", 1 },
      { "src/shaders/bgfx/fs_pp_tonemap.sc", 1 },
      { "src/shaders/hlsl_glsl/FBShader.glfx", 11 },
      { "src/shaders/hlsl_glsl/FBShader.hlsl", 11 },
   };

   for (const ShaderExpectation& shader : shaders)
   {
      CAPTURE(shader.path);
      const std::string text = ReadRepoFile(shader.path);
      // Upstream e0291377 fixed "blurs" to "blur" in every AO half-texel comment.
      CHECK(CountOccurrences(text, "shift half a texel to blur over 2x2 window") == shader.corrected);
      CHECK(text.find("blurs over") == std::string::npos);
      // The comment-only change must leave the half-texel AO sampling itself in place.
      CHECK(CountOccurrences(text, "0.5*w_h_height.xy") >= shader.corrected);
   }

   SUBCASE("Whitespace-only alignment changes in fs_pp_ao_display.sc came in")
   {
      const std::string display = ReadRepoFile("src/shaders/bgfx/fs_pp_ao_display.sc");
      CHECK(display.find("uniform vec4 w_h_height;    // w_h_height.xy contains inverse size of source texture (1/w, 1/h)\n") != std::string::npos);
      CHECK(display.find("SAMPLER2DSTEREO(tex_ao, 3); // Ambient Occlusion\n") != std::string::npos);
      CHECK(display.find("SAMPLER2DSTEREO(tex_ao,              3)") == std::string::npos);
      CHECK(display.find("uniform vec4 w_h_height; // w_h_height") == std::string::npos);
   }

   SUBCASE("Comment fix does not change the AO sampling expressions")
   {
      const std::string ao = ReadRepoFile("src/shaders/bgfx/fs_pp_ao.sc");
      CHECK(ao.find("texStereoNoLod(tex_ao, v_texcoord0 - 0.5*w_h_height.xy).x") != std::string::npos);
      const std::string tonemap = ReadRepoFile("src/shaders/bgfx/fs_pp_tonemap.sc");
      CHECK(tonemap.find("result *= texStereoNoLod(tex_ao, v_texcoord0 - 0.5*w_h_height.xy).x; // shift half a texel to blur over 2x2 window") != std::string::npos);
      for (const char* path : { "src/shaders/hlsl_glsl/FBShader.glfx", "src/shaders/hlsl_glsl/FBShader.hlsl" })
      {
         CAPTURE(path);
         const std::string fb = ReadRepoFile(path);
         // The GL shader samples tex0 with texStereoNoLod; the HLSL shader samples IN.tex0 with texNoLod.
         const bool glSampling = fb.find("float result = texStereoNoLod(tex_ao, tex0 - 0.5*w_h_height.xy).x; // shift half a texel to blur over 2x2 window") != std::string::npos;
         const bool hlslSampling = fb.find("float result = texNoLod(tex_ao, IN.tex0 - 0.5*w_h_height.xy).x; // shift half a texel to blur over 2x2 window") != std::string::npos;
         CHECK((glSampling != hlslSampling));
      }
   }
}

TEST_CASE("Upstream merge e1e5aeae: LiveUI debug leftovers are removed and fork updater UI remains")
{
   const std::string cpp = ReadRepoFile("src/ui/live/LiveUI.cpp");
   const std::string header = ReadRepoFile("src/ui/live/LiveUI.h");

   SUBCASE("Debug logging added for #4525 is gone (upstream c2d648b4)")
   {
      for (const std::string& text : { cpp, header })
      {
         CHECK(text.find("REMOVE AGAIN") == std::string::npos);
         CHECK(text.find("m_lastUILayout") == std::string::npos);
         CHECK(text.find("diagnoses #4525") == std::string::npos);
      }
      CHECK(cpp.find("UI rotation {} for render target") == std::string::npos);
      CHECK(header.find("std::array<int, 11>") == std::string::npos);
   }

   SUBCASE("Orientation handling in NewFrame is intact and ends right after the swap")
   {
      const std::string body = FunctionBody(cpp, "void LiveUI::NewFrame()");
      REQUIRE_FALSE(body.empty());
      const std::string expected =
         "      m_rotate = uiView->GetOutputOrientation();\n"
         "      if (m_rotate == 1 || m_rotate == 3)\n"
         "      {\n"
         "         std::swap(io.DisplaySize.x, io.DisplaySize.y);\n"
         "         std::swap(io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);\n"
         "      }\n"
         "   }\n";
      CHECK(body.find(expected) != std::string::npos);
      CHECK(body.find("SDL_GetWindowSizeInPixels") == std::string::npos);
      CHECK(header.find("   int m_rotate = 0;\n   void HandleTrackpadFingers(const SDL_TouchFingerEvent &e);\n") != std::string::npos);
      CHECK(header.find("int GetUIOrientation() const { return m_rotate; }") != std::string::npos);
   }

   SUBCASE("Fork auto-updater UI in LiveUI survives the merge")
   {
      CHECK(cpp.find("#include \"utils/GitHubUpdater.h\"") != std::string::npos);
      CHECK(cpp.find("void LiveUI::UpdateAutoUpdaterUI()") != std::string::npos);
      CHECK(cpp.find("VPX::GitHubUpdater::GetInstance()") != std::string::npos);
      CHECK(CountOccurrences(cpp, "UpdateAutoUpdaterUI()") >= 2);
      CHECK(header.find("void UpdateAutoUpdaterUI();") != std::string::npos);
      CHECK(header.find("bool IsUpdatePromptOpen() const { return m_updatePromptOpen; }") != std::string::npos);
      CHECK(header.find("bool IsInGameUISessionActive() const { return m_inGameUI.IsUISessionActive(); }") != std::string::npos);
      CHECK(header.find("bool m_updateToastShown = false;") != std::string::npos);
      CHECK(header.find("bool m_updatePromptOpen = false;") != std::string::npos);
      CHECK(header.find("int m_updatePromptFocusIndex = 0;") != std::string::npos);
      CHECK(header.find("static void LogNotificationIfError(const string &message);") != std::string::npos);
   }

   SUBCASE("Earlier merge results and fork versioning are still present")
   {
      const std::string editor = ReadRepoFile("src/ui/win/WinEditor.cpp");
      const std::string apply = FunctionBody(editor, "void WinEditor::ApplyWindowTitle()");
      REQUIRE_FALSE(apply.empty());
      CHECK(apply.find("::RedrawWindow(hwnd, nullptr, nonClient, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOCHILDREN);") != std::string::npos);
      CHECK(editor.find("#include \"utils/ForkVersionDisplay.h\"") != std::string::npos);

      const std::string version = VPX::GetForkVersionShort();
      REQUIRE_FALSE(version.empty());
      CHECK(VPX::FormatDocumentWindowTitle("table.vpx", true, "Visual Pinball X", version, 0, "") == "table.vpx* - Visual Pinball X " + version);
      CHECK(VPX::FormatDocumentWindowTitle("table.vpx", false, "Visual Pinball X", version, 0, "") == "table.vpx - Visual Pinball X " + version);
   }
}
