// license:GPLv3+

// Regression tests for the merges of upstream vpinball/vpinball master (60138bc76, e1e5aeae, 095a1844, 8e216d8c, 3c0fa80d, f75db2f4) into this fork.
// Upstream f75db2f4 (after 10.9.0 RC5) adds the position-only plunger release fix (eb2c5eb7), BGFX sampler resource reuse and
// mouse cursor persistence across player sessions; it merges cleanly and must keep the fork title, tray icon and shared windows.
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
   #include <functional>
   #include <string>
   #include <vector>
   using std::string;
   using std::vector;
   struct RECT { long left, top, right, bottom; };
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

#include "input/TouchRegions.h"
#include "input/WindowsKeyHookPolicy.h"
#include "utils/ForkVersionDisplay.h"

#include "doctest.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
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
   CHECK(config.find("PINMAME_SHA=3fe92b8ff62edc7e762a7db99dde77c6ad450f66") != std::string::npos); // bumped again by upstream 9d16f007, f645845d, 46cea7b8, then e71d05dd
   CHECK(config.find("PINMAME_SHA=9ea4a9964761fc6f731044c95b551c6ac06e1c7a") == std::string::npos);

   const std::string capture = ReadRepoFile("src/core/CaptureSpec.cpp");
   CHECK(capture.find("if (!playfieldViewMode.empty() && playfieldViewMode != \"default\" && playfieldViewMode != \"system\")\n      {\n") != std::string::npos); // Literals cleaned up by upstream 2f9aae80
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
      CHECK(header.find("bool IsUpdatePromptOpen() const { return m_updatePromptOpen || IsUpdateInstallBlockingInput(); }") != std::string::npos);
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

TEST_CASE("Upstream merge 095a1844: dependency pins for PinMAME and libdof are bumped")
{
   const std::string config = ReadRepoFile("platforms/config.sh");

   SUBCASE("PinMAME moved to ffbbda99 (upstream 9d16f007, fix #4869), then f8e491df (f645845d), then 9821572f (46cea7b8), then 884cf280 (e71d05dd)")
   {
      CHECK(config.find("PINMAME_SHA=3fe92b8ff62edc7e762a7db99dde77c6ad450f66\n") != std::string::npos);
      CHECK(config.find("PINMAME_SHA=ffbbda9950f9bfbc2e37e7113c93526a67e8fc80") == std::string::npos);
      CHECK(config.find("PINMAME_SHA=1c95b352357629060b383d5d2cf4d1b288efe083") == std::string::npos);
      CHECK(CountOccurrences(config, "PINMAME_SHA=") == 1);
      // Related PinMAME data pins are untouched by this update.
      CHECK(config.find("PINMAME_MEMMAPS_SHA=62075eb72c6a6fbf158f9dc0b2e181a27417acd4") != std::string::npos);
      CHECK(config.find("PINMAME_GAMEDEFS_SHA=47f78fea24a3a8750984c1126454708956d3bf55") != std::string::npos);
   }

   SUBCASE("libdof moves to 6af75708 (upstream 36a7d964, mx and pinone updates)")
   {
      CHECK(config.find("LIBDOF_SHA=339cc2e8487dcaf2bcbd55ff7bd111160f5c4d4d\n") != std::string::npos);
      CHECK(config.find("LIBDOF_SHA=6a68c91cec3e2aee2e7df1fc6570541e37a7f6e4") == std::string::npos);
      CHECK(CountOccurrences(config, "LIBDOF_SHA=") == 1);
   }

   SUBCASE("Both pins are full 40 character hex commit ids")
   {
      for (const std::string& key : { std::string("PINMAME_SHA="), std::string("LIBDOF_SHA=") })
      {
         CAPTURE(key);
         const std::size_t pos = config.find(key);
         REQUIRE(pos != std::string::npos);
         const std::size_t start = pos + key.size();
         const std::size_t end = config.find('\n', start);
         REQUIRE(end != std::string::npos);
         const std::string sha = config.substr(start, end - start);
         CHECK(sha.size() == 40);
         CHECK(std::all_of(sha.begin(), sha.end(), [](unsigned char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }));
      }
   }
}

namespace
{

// Mirrors the core.vbs PinMAMETimer_Timer decision about the flipper solenoid.
// useSolenoidsReads counts how often UseSolenoids would be evaluated, which is what raised an error on
// tables without a ROM that never define it.
struct SolenoidDecision
{
   int flipSol = -1;
   int useSolenoidsReads = 0;
};

// Before upstream 43b78743: flipSol = -1 : If UseSolenoids > 1 Then flipSol = vpmFlips.Solenoid
SolenoidDecision OldSolenoidDecision(int changedSolenoids, int useSolenoids, int vpmFlipsSolenoid)
{
   SolenoidDecision d;
   (void)changedSolenoids;
   d.useSolenoidsReads++;
   if (useSolenoids > 1)
      d.flipSol = vpmFlipsSolenoid;
   return d;
}

// After upstream 43b78743: UseSolenoids is only read when UBound(ChgSol) >= 0.
SolenoidDecision NewSolenoidDecision(int changedSolenoids, int useSolenoids, int vpmFlipsSolenoid)
{
   SolenoidDecision d;
   if (changedSolenoids - 1 >= 0) // UBound of an array with changedSolenoids entries
   {
      d.useSolenoidsReads++;
      if (useSolenoids > 1)
         d.flipSol = vpmFlipsSolenoid;
   }
   return d;
}

} // namespace

TEST_CASE("Upstream merge 095a1844: core.vbs skips the UseSolenoids read when no solenoid changed")
{
   const std::string core = ReadRepoFile("src/scripts/core.vbs");
   const std::string body = FunctionBody(core, "Sub PinMAMETimer_Timer");
   REQUIRE_FALSE(body.empty());

   SUBCASE("The guard surrounds the UseSolenoids read")
   {
      const std::string expected =
         "\t\tflipSol = -1\n"
         "\t\tIf UBound(ChgSol) >= 0 Then ' Without any change, do not touch UseSolenoids: tables without a ROM may not define it\n"
         "\t\t\tIf UseSolenoids > 1 Then flipSol = vpmFlips.Solenoid\n"
         "\t\tEnd If\n"
         "\t\tFor ii = 0 To UBound(ChgSol)\n";
      CHECK(body.find(expected) != std::string::npos);
      // The old one-line form read UseSolenoids unconditionally.
      CHECK(body.find("flipSol = -1 : If UseSolenoids > 1 Then") == std::string::npos);
      // The guard sits inside the "If Not IsEmpty(ChgSol)" block and before the change loop.
      const std::size_t notEmpty = body.find("If Not IsEmpty(ChgSol) Then");
      const std::size_t guard = body.find("If UBound(ChgSol) >= 0 Then");
      const std::size_t loop = body.find("For ii = 0 To UBound(ChgSol)");
      REQUIRE(notEmpty != std::string::npos);
      REQUIRE(guard != std::string::npos);
      REQUIRE(loop != std::string::npos);
      CHECK(notEmpty < guard);
      CHECK(guard < loop);
      CHECK(CountOccurrences(body, "If UBound(ChgSol) >= 0 Then") == 1);
   }

   SUBCASE("No solenoid change: UseSolenoids is not read and flipSol stays -1")
   {
      for (const int useSolenoids : { 0, 1, 2, 3 })
      {
         CAPTURE(useSolenoids);
         const SolenoidDecision d = NewSolenoidDecision(0, useSolenoids, 46);
         CHECK(d.useSolenoidsReads == 0);
         CHECK(d.flipSol == -1);
         // The previous code always evaluated UseSolenoids, even for an empty change list.
         CHECK(OldSolenoidDecision(0, useSolenoids, 46).useSolenoidsReads == 1);
      }
   }

   SUBCASE("With solenoid changes the flipper solenoid handling is unchanged")
   {
      for (const int changed : { 1, 2, 5, 32 })
      {
         CAPTURE(changed);
         for (const int useSolenoids : { 0, 1, 2, 3 })
         {
            CAPTURE(useSolenoids);
            const SolenoidDecision before = OldSolenoidDecision(changed, useSolenoids, 46);
            const SolenoidDecision after = NewSolenoidDecision(changed, useSolenoids, 46);
            CHECK(after.flipSol == before.flipSol);
            CHECK(after.useSolenoidsReads == 1);
            CHECK(after.flipSol == (useSolenoids > 1 ? 46 : -1));
         }
      }
      // Boundary: UseSolenoids == 1 does not redirect the flippers, 2 does.
      CHECK(NewSolenoidDecision(1, 1, 46).flipSol == -1);
      CHECK(NewSolenoidDecision(1, 2, 46).flipSol == 46);
      CHECK(NewSolenoidDecision(1, 2, 48).flipSol == 48);
   }
}

namespace
{

// Label shown for the "Default" entry of the graphics backend list (upstream 095a1844).
std::string DefaultBackendLabel(const std::string& defaultInUse)
{
   return defaultInUse.empty() ? "Default" : "Default (" + defaultInUse + ')';
}

// Index lookup used by the live and stored getters: an unset or unknown backend resolves to "Default" (index 0).
int BackendIndex(const std::vector<std::string>& renderers, const std::string& setting)
{
   const auto it = std::find(renderers.begin(), renderers.end(), setting);
   const int index = it == renderers.end() ? -1 : static_cast<int>(it - renderers.begin());
   return std::max(0, index);
}

} // namespace

TEST_CASE("Upstream merge 095a1844: graphics settings show which backend Default picked (#4860)")
{
   const std::string page = ReadRepoFile("src/ui/live/ingameui/GraphicSettingsPage.cpp");
   const std::string rd = ReadRepoFile("src/renderer/RenderDevice.cpp");
   const std::string rdh = ReadRepoFile("src/renderer/RenderDevice.h");

   SUBCASE("RenderDevice records whether the Default backend was requested")
   {
      const std::string getter = FunctionBody(rd, "string RenderDevice::GetDefaultBackendInUse() const");
      REQUIRE_FALSE(getter.empty());
      CHECK(getter.find("return m_defaultBackendRequested ? bgfxRendererName(bgfx::getRendererType()) : string();") != std::string::npos);
      CHECK(rd.find("m_defaultBackendRequested = init.type == bgfx::RendererType::Count;") != std::string::npos);
      // The flag is decided after the Noop placeholder is mapped to Count (the default request).
      const std::size_t noop = rd.find("if (init.type == bgfx::RendererType::Noop)\n      init.type = bgfx::RendererType::Count;");
      const std::size_t flag = rd.find("m_defaultBackendRequested = init.type == bgfx::RendererType::Count;");
      REQUIRE(noop != std::string::npos);
      REQUIRE(flag != std::string::npos);
      CHECK(noop < flag);
      CHECK(rdh.find("string GetDefaultBackendInUse() const;") != std::string::npos);
      CHECK(rdh.find("bool m_defaultBackendRequested = false;") != std::string::npos);
   }

   SUBCASE("The settings page decorates only the label, not the stored backend names")
   {
      CHECK(page.find("renderers.insert(renderers.begin(), \"Default\"s);") != std::string::npos);
      CHECK(page.find("vector<string> labels = renderers;") != std::string::npos);
      CHECK(page.find("if (const string defaultInUse = m_player->m_renderer->m_renderDevice->GetDefaultBackendInUse(); !defaultInUse.empty())") != std::string::npos);
      CHECK(page.find("labels[0] = \"Default (\" + defaultInUse + ')';") != std::string::npos);
      CHECK(page.find("\"Graphics Backend\"s, \"\"s, false, 0, 0, labels)") != std::string::npos);
      CHECK(page.find("\"Graphics Backend\"s, \"\"s, false, 0, 0, renderers)") == std::string::npos);
      // Selection and persistence still use the undecorated names, so "Default" is what gets saved.
      CHECK(CountOccurrences(page, "FindIndexOf(renderers, ") == 2);
      CHECK(page.find("FindIndexOf(labels,") == std::string::npos);
      CHECK(page.find("SetPlayer_GfxBackend(renderers[v], false);") != std::string::npos);
      CHECK(page.find("SetPlayer_GfxBackend(labels[v]") == std::string::npos);
   }

   SUBCASE("Label text for default and explicit backends")
   {
      // Explicit backend: GetDefaultBackendInUse() is empty, the entry stays "Default".
      CHECK(DefaultBackendLabel("") == "Default");
      CHECK(DefaultBackendLabel("Direct3D11") == "Default (Direct3D11)");
      CHECK(DefaultBackendLabel("Vulkan") == "Default (Vulkan)");
      CHECK(DefaultBackendLabel("OpenGL") == "Default (OpenGL)");

      std::vector<std::string> renderers = { "Direct3D11", "Direct3D12", "Vulkan", "OpenGL" };
      renderers.insert(renderers.begin(), "Default");
      std::vector<std::string> labels = renderers;
      labels[0] = DefaultBackendLabel("Direct3D11");
      REQUIRE(labels.size() == renderers.size());
      CHECK(labels[0] == "Default (Direct3D11)");
      for (std::size_t i = 1; i < labels.size(); ++i)
         CHECK(labels[i] == renderers[i]);

      // Indices are resolved against the undecorated names.
      CHECK(BackendIndex(renderers, "Default") == 0);
      CHECK(BackendIndex(renderers, "") == 0);
      CHECK(BackendIndex(renderers, "NoSuchBackend") == 0);
      CHECK(BackendIndex(renderers, "Vulkan") == 3);
      CHECK(BackendIndex(renderers, "OpenGL") == 4);
      // The decorated label is never a stored value, so it would fall back to index 0 as well.
      CHECK(BackendIndex(renderers, "Default (Direct3D11)") == 0);
      CHECK(renderers[0] == "Default");
   }

   SUBCASE("Fork window title in RenderDevice survives the merge")
   {
      CHECK(rd.find("#include \"utils/ForkVersionDisplay.h\"") != std::string::npos);
      // Upstream 8e7882d4 made the VR desktop mirror a shared window: the fork title is passed to GetOrCreate.
      CHECK(rd.find("VPX::Window::GetOrCreate(\n         VPX::GetWindowTitle(\"Visual Pinball Desktop Display\"), g_settingsService.GetActiveSettings(), VPXWindowId::VPXWINDOW_Playfield") != std::string::npos);
      CHECK(rd.find("GetOrCreate(\"Visual Pinball Desktop Display\"s,") == std::string::npos);
      CHECK(rd.find("new VPX::Window(\"Visual Pinball Desktop Display\"s,") == std::string::npos);
   }
}

TEST_CASE("Upstream merge 095a1844: ByRef script arguments are not written back (#4875)")
{
   const std::string script = ReadRepoFile("src/core/DynamicScript.cpp");

   SUBCASE("Invoke releases the converted arguments without writing them back")
   {
      const std::string invoke = FunctionBody(script, "HRESULT DynamicTypeLibrary::Invoke(");
      REQUIRE_FALSE(invoke.empty());
      const std::string expected =
         "   // Release the converted arguments. Byref arguments (VBScript variables) are not written back: plugin members only take\n"
         "   // inputs, and writing back would replace the variable by its converted value (1.6 passed as an int would become 2)\n"
         "   for (unsigned int i = 0; i < pDispParams->cArgs; i++)\n"
         "      ReleaseScriptVariant(memberDef.callArgType[i], args[i]);\n"
         "   if (callResult != S_OK)\n"
         "      return callResult;\n";
      CHECK(invoke.find(expected) != std::string::npos);
      // The removed write-back converted the result back into the caller's variable.
      CHECK(invoke.find("VariantChangeType(cv, &varValue") == std::string::npos);
      CHECK(invoke.find("Failed to update byref COM argument after call") == std::string::npos);
      CHECK(script.find("not really needed as we do not allow byref arguments in script") == std::string::npos);
      // Arguments are still released when the call failed: the release loop precedes the error return.
      const std::size_t release = invoke.find("ReleaseScriptVariant(memberDef.callArgType[i], args[i]);");
      const std::size_t errorReturn = invoke.find("if (callResult != S_OK)\n      return callResult;");
      REQUIRE(release != std::string::npos);
      REQUIRE(errorReturn != std::string::npos);
      CHECK(release < errorReturn);
      // Exactly two releases of converted call arguments remain: the argument conversion failure path and the end of the call.
      CHECK(CountOccurrences(invoke, "ReleaseScriptVariant(memberDef.callArgType[") == 2);
   }

   SUBCASE("Byref arguments are still accepted as inputs")
   {
      CHECK(script.find("// byref arguments (they are not written back after the call, see Invoke)") != std::string::npos);
      CHECK(script.find("if (V_VT(cv) == (VT_BYREF | VT_VARIANT))\n      return COMToScriptVariant(V_VARIANTREF(cv), type, sv);") != std::string::npos);
      CHECK(script.find("while ((V_VT(arg) == (VT_BYREF | VT_VARIANT)) && (V_VARIANTREF(arg) != nullptr))") != std::string::npos);
   }

   SUBCASE("A VBScript variable keeps its own value and type")
   {
      // Model of the reported case: 1.6 passed ByRef to an integer plugin argument.
      const double callerVariable = 1.6;
      const int convertedArgument = static_cast<int>(std::lround(callerVariable)); // plugin input conversion
      CHECK(convertedArgument == 2);
      const auto writeBack = [](double& variable, int converted) { variable = static_cast<double>(converted); };
      double oldBehavior = callerVariable;
      writeBack(oldBehavior, convertedArgument);
      CHECK(oldBehavior == doctest::Approx(2.0)); // the bug: the variable was replaced by 2
      const double newBehavior = callerVariable; // no write-back
      CHECK(newBehavior == doctest::Approx(1.6));
   }
}

namespace
{

struct AlphaLayout
{
   int id;
   std::vector<int> displays; // element counts, first entry is the display count in the source table
};

// Layout table from plugins/alphadmd/alphadmd.cpp after upstream 9d16f007 and f645845d (Police Force uses the Taxi layout).
const std::vector<AlphaLayout> kAlphaLayouts = {
   { 1, { 6, 6, 6, 6, 2, 2 } },
   { 2, { 7, 7, 7, 7 } },
   { 3, { 7, 7, 7, 7, 2, 2 } },
   { 4, { 4, 4, 4, 4, 4, 4, 2, 2 } },
   { 5, { 16, 16, 7 } },
   { 6, { 16, 16 } },
   { 7, { 20, 20 } },
   { 8, { 7, 7, 2, 2, 12 } },
   { 9, { 7, 4, 16, 16 } },
   { 10, { 7, 7, 7, 7, 2, 2, 2, 2, 2 } },
   { 11, { 6, 6, 6, 6, 2, 2, 6 } },
};

// Model of the upstream layout matching: the longest layout matching the first displays; later displays must be
// smaller than the largest matched display; more than 128 elements in total is rejected.
int MatchAlphaLayout(const std::vector<int>& sources)
{
   int selected = 0;
   std::size_t matchedDisplays = 0;
   for (const AlphaLayout& layout : kAlphaLayouts)
   {
      const std::size_t n = layout.displays.size();
      if (n > sources.size() || n <= matchedDisplays)
         continue;
      bool match = true;
      int largest = 0;
      for (std::size_t j = 0; match && j < n; ++j)
      {
         match = layout.displays[j] == sources[j];
         largest = std::max(largest, layout.displays[j]);
      }
      for (std::size_t j = n; match && j < sources.size(); ++j)
         match = sources[j] < largest;
      if (match)
      {
         selected = layout.id;
         matchedDisplays = n;
      }
   }
   int total = 0;
   for (const int s : sources)
      total += s;
   if (total > 128)
      selected = 0;
   return selected;
}

} // namespace

TEST_CASE("Upstream merge 095a1844: AlphaDMD layouts match PinMAME identify frames (#4869)")
{
   const std::string dmd = ReadRepoFile("plugins/alphadmd/alphadmd.cpp");

   SUBCASE("Layout table and matching rules from the source")
   {
      CHECK(dmd.find("{ DmdLayouts::Layout_2x7_2x2_1x16, 5, 7, 7, 2, 2, 12 }, // Hyperball (12 character alphanumeric display)") != std::string::npos);
      // f645845d: PinMAME now reports Police Force like Taxi (2x16 then the 7 digit display), the 8,16,16 matcher is gone.
      CHECK(dmd.find("Layout_1x7_2x16") == std::string::npos);
      CHECK(dmd.find("{ DmdLayouts::Layout_2x16_1x7, 3, 16, 16, 7 }, // S11") != std::string::npos);
      CHECK(dmd.find("case Layout_2x16_1x7: // Taxi, Police Force") != std::string::npos);
      CHECK(dmd.find("static constexpr int layouts[12][16] = {") != std::string::npos);
      CHECK(dmd.find("for (size_t i = 1; i < std::size(layouts); i++)") != std::string::npos);
      CHECK(dmd.find("if (nDisplays > selectedSources.size() || nDisplays <= matchedDisplays)") != std::string::npos);
      CHECK(dmd.find("match = static_cast<int>(selectedSources[j].nElements) < largest;") != std::string::npos);
      CHECK(dmd.find("if (totalElements > 128) // Size of the segment buffers (CORE_SEGCOUNT in PinMAME)") != std::string::npos);
      CHECK(dmd.find("DrawDisplay(68, 1, lum, selectedSources[0], false, 1);") == std::string::npos);
      CHECK(dmd.find("firstElement") == std::string::npos);
      CHECK(dmd.find("void DrawDisplay(int x, const int y, float*& lum, const SegSrcId& segSrc, const bool large)") != std::string::npos);
      // Riverboat Gambler: 7 digit display on the right, 4 digit one on the left.
      CHECK(dmd.find("DrawDisplay(68, 1, lum, selectedSources[0], false);\n         DrawDisplay(4, 1, lum, selectedSources[1], false);") != std::string::npos);
      // Black Hole / Haunted House / Eclipse are rendered, Zaccaria stays unsupported.
      CHECK(dmd.find("case Layout_4x6_2x2_1x6: return; // Unsupported") == std::string::npos);
      CHECK(dmd.find("_2x6Num10_2x6Num10_4x1Num(m_seg_data);") != std::string::npos);
      // Hardware generation comes from PinMAME and selects numeric variants.
      CHECK(dmd.find("renderer = std::make_unique<AlphaDMDRenderer>(selectedGroupId, selectedLayout, state.hardwareGen);") != std::string::npos);
      CHECK(dmd.find("(m_hardwareGen & PINMAME_HARDWARE_GEN_S9)") != std::string::npos);
      CHECK(dmd.find("#include \"pinmame/libpinmame.h\"") != std::string::npos);
   }

   SUBCASE("Newly supported games match their layouts")
   {
      CHECK(MatchAlphaLayout({ 16, 16, 7 }) == 5); // Police Force, now reported like Taxi (f645845d)
      CHECK(MatchAlphaLayout({ 8, 16, 16 }) == 0); // the old Police Force report is no longer matched
      CHECK(MatchAlphaLayout({ 7, 7, 2, 2, 12 }) == 8); // Hyperball
      CHECK(MatchAlphaLayout({ 7, 4, 16, 16 }) == 9); // Riverboat Gambler
      CHECK(MatchAlphaLayout({ 6, 6, 6, 6, 2, 2, 6 }) == 11); // Black Hole, Haunted House, Eclipse
      CHECK(MatchAlphaLayout({ 7, 7, 7, 7, 2, 2, 2, 2, 2 }) == 10); // Medusa
   }

   SUBCASE("Small extra displays after the matched ones are ignored, equal ones are not")
   {
      CHECK(MatchAlphaLayout({ 16, 16, 2 }) == 6); // e.g. a bonus/match display after 2x16
      CHECK(MatchAlphaLayout({ 16, 16, 1, 2 }) == 6);
      CHECK(MatchAlphaLayout({ 7, 7, 7, 7, 2, 2, 1 }) == 3);
      CHECK(MatchAlphaLayout({ 16, 16, 16 }) == 0); // extra display as large as the matched ones: more players
      CHECK(MatchAlphaLayout({ 7, 7, 7, 7, 7 }) == 0);
      // Longest match wins when a shorter layout is also a prefix.
      CHECK(MatchAlphaLayout({ 7, 7, 7, 7, 2, 2 }) == 3);
      CHECK(MatchAlphaLayout({ 7, 7, 7, 7 }) == 2);
   }

   SUBCASE("Unknown, short and oversized layouts are rejected")
   {
      CHECK(MatchAlphaLayout({}) == 0);
      CHECK(MatchAlphaLayout({ 16 }) == 0);
      CHECK(MatchAlphaLayout({ 5, 5, 5, 5 }) == 0);
      CHECK(MatchAlphaLayout({ 7, 16, 16 }) == 0); // Police Force without the leading unused digit
      std::vector<int> huge(8, 20); // 160 elements > 128
      CHECK(MatchAlphaLayout(huge) == 0);
   }
}

TEST_CASE("Upstream merge 095a1844: earlier merge results and fork customizations remain")
{
   const std::string editor = ReadRepoFile("src/ui/win/WinEditor.cpp");
   const std::string apply = FunctionBody(editor, "void WinEditor::ApplyWindowTitle()");
   REQUIRE_FALSE(apply.empty());
   CHECK(apply.find("::RedrawWindow(hwnd, nullptr, nonClient, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOCHILDREN);") != std::string::npos);
   CHECK(editor.find("#include \"utils/ForkVersionDisplay.h\"") != std::string::npos);

   const std::string live = ReadRepoFile("src/ui/live/LiveUI.cpp");
   CHECK(live.find("void LiveUI::UpdateAutoUpdaterUI()") != std::string::npos);
   CHECK(live.find("#include \"utils/GitHubUpdater.h\"") != std::string::npos);
   CHECK(std::filesystem::exists(FindRepoRoot() / "src" / "utils" / "GitHubUpdater.cpp"));

   const std::string readme = ReadRepoFile("README.md");
   CHECK(readme.find("# Visual Pinball (Unofficial Fork)") != std::string::npos);

   const std::string version = VPX::GetForkVersionShort();
   REQUIRE_FALSE(version.empty());
   CHECK(VPX::FormatDocumentWindowTitle("table.vpx", true, "Visual Pinball X", version, 0, "") == "table.vpx* - Visual Pinball X " + version);
   CHECK(VPX::FormatDocumentWindowTitle("table.vpx", false, "Visual Pinball X", version, 0, "") == "table.vpx - Visual Pinball X " + version);

   const std::string player = ReadRepoFile("src/media/MediaPlayer.cpp");
   CHECK(player.find("if (m_sendErrors <= 3 || (m_sendErrors & (m_sendErrors - 1)) == 0)") != std::string::npos);
}

// ---------------------------------------------------------------------------------------------------------------------
// Upstream merge 8e216d8c (34 commits after 095a1844): touch controls rework, INI string quoting, core.vbs VP-PROC states,
// plunger rest after Fire, PinMAME device mode, renderer nudge/insert ordering, Police Force on the Taxi layout.
// ---------------------------------------------------------------------------------------------------------------------

namespace
{

struct TouchEventLog
{
   std::vector<std::pair<unsigned int, bool>> events;
   TouchRegions MakeRegions()
   {
      return TouchRegions([this](unsigned int actionId, bool isPressed) { events.emplace_back(actionId, isPressed); });
   }
};

RECT MakeRect(int left, int top, int right, int bottom)
{
   RECT rc {};
   rc.left = left;
   rc.top = top;
   rc.right = right;
   rc.bottom = bottom;
   return rc;
}

// Model of the merged InputManager::PushTouchEvent gating (see the source checks below): releases always reach the
// regions first (upstream 556320a8), presses are dropped while a menu is open or the in-game UI session is still
// closing (fork guard), during startup, in VR and in frontend/capture modes.
struct TouchGate
{
   bool startupFramesDone = true;
   bool isVR = false;
   bool frontendOrCapture = false;
   bool menuOpened = false;
   bool inGameUISessionActive = false;
};

enum class TouchOutcome
{
   Released,
   Dropped,
   Pressed,
};

TouchOutcome PushTouch(const TouchGate& gate, bool isPressed)
{
   if (!isPressed)
      return TouchOutcome::Released;
   if (!gate.startupFramesDone || gate.isVR || gate.frontendOrCapture)
      return TouchOutcome::Dropped;
   if (gate.menuOpened || gate.inGameUISessionActive)
      return TouchOutcome::Dropped;
   return TouchOutcome::Pressed;
}

// Copies of the LayeredINIPropertyStore helpers from upstream f7c4b011 / d6e28662 / 7c6afeb4 (the source checks below
// verify the source still holds these exact lines).
bool ModelIsINIWhitespace(const char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
bool ModelIsEncodedINIString(const std::string& value) { return value.size() >= 2 && value.front() == '"' && value.back() == '"'; }
bool ModelNeedsINIQuotes(const std::string& value)
{
   return !value.empty() && (ModelIsINIWhitespace(value.front()) || ModelIsINIWhitespace(value.back()) || ModelIsEncodedINIString(value));
}
std::string ModelDecodeINIString(const std::string& value)
{
   if (!ModelIsEncodedINIString(value))
      return value;
   std::string inner = value.substr(1, value.size() - 2);
   if (inner.find('"') == std::string::npos || ModelNeedsINIQuotes(inner))
      return inner;
   return value;
}
std::string ModelEncodeINIString(const std::string& value)
{
   std::string encoded = value;
   std::ranges::replace(encoded, '\n', ' ');
   std::ranges::replace(encoded, '\r', ' ');
   if (ModelNeedsINIQuotes(encoded))
      encoded = '"' + encoded + '"';
   return encoded;
}
// The INI reader trims surrounding whitespace of the raw value before it is decoded.
std::string ModelTrimINI(const std::string& value)
{
   std::size_t b = 0, e = value.size();
   while (b < e && ModelIsINIWhitespace(value[b]))
      ++b;
   while (e > b && ModelIsINIWhitespace(value[e - 1]))
      --e;
   return value.substr(b, e - b);
}
std::string ModelRoundTripINI(const std::string& value) { return ModelDecodeINIString(ModelTrimINI(ModelEncodeINIString(value))); }

// core.vbs PinMAMETimer_Timer after upstream 652330a8: VP-PROC reports booleans (True is -1), so the state goes through Abs.
double SolenoidState(double changed, double pwmScale) { return std::fabs(changed) * pwmScale; }
bool SolenoidOn(double changed, double pwmScale, bool solOnAboveZero)
{
   const double state = SolenoidState(changed, pwmScale);
   return solOnAboveZero ? state > 0. : state >= 0.5;
}

// hitplunger.cpp UpdateVelocities after upstream 6329a764: the target position without mech plunger is fixed at 0 (rest).
float PlungerSyncTarget(bool isMech, bool hasHandler, float handlerPos, float restPos)
{
   return !isMech ? 0.f : hasHandler ? handlerPos : restPos;
}

} // namespace

TEST_CASE("Upstream merge 8e216d8c: touch regions press, share and release actions per finger (556320a8)")
{
   TouchEventLog log;
   TouchRegions regions = log.MakeRegions();
   regions.SetRegions({
      { MakeRect(0, 50, 30, 80), 1, "Left Flipper" },
      { MakeRect(0, 50, 30, 80), 2, "" }, // staged left flipper shares the area
      { MakeRect(70, 50, 100, 80), 3, "Right Flipper" },
      { MakeRect(30, 80, 70, 100), 4, "Lockbar" },
   });
   REQUIRE(regions.GetRegions().size() == 4);

   SUBCASE("A press inside a region fires every action of the overlapping regions once")
   {
      regions.Press(1, 10, 15.f, 60.f);
      REQUIRE(log.events.size() == 2);
      CHECK(log.events[0] == std::make_pair(1u, true));
      CHECK(log.events[1] == std::make_pair(2u, true));
      CHECK(regions.IsActionPressed(1));
      CHECK(regions.IsActionPressed(2));
      CHECK_FALSE(regions.IsActionPressed(3));
      regions.Release(1, 10);
      REQUIRE(log.events.size() == 4);
      CHECK(log.events[2] == std::make_pair(1u, false));
      CHECK(log.events[3] == std::make_pair(2u, false));
      CHECK_FALSE(regions.IsActionPressed(1));
   }

   SUBCASE("Region edges are inclusive and presses outside every region are ignored")
   {
      regions.Press(1, 1, 0.f, 50.f);
      CHECK(regions.IsActionPressed(1));
      regions.Press(1, 2, 30.f, 80.f); // corner shared with the lockbar (30..70 x 80..100)
      CHECK(regions.IsActionPressed(4));
      const std::size_t before = log.events.size();
      regions.Press(1, 3, 50.f, 10.f);
      CHECK(log.events.size() == before);
      regions.Release(1, 3); // unknown finger: no-op
      CHECK(log.events.size() == before);
   }

   SUBCASE("Two fingers on the same action: pressed once, released with the last finger")
   {
      regions.Press(1, 1, 80.f, 60.f);
      regions.Press(1, 2, 90.f, 70.f);
      CHECK(std::ranges::count(log.events, std::make_pair(3u, true)) == 1);
      regions.Release(1, 1);
      CHECK(regions.IsActionPressed(3));
      CHECK(std::ranges::count(log.events, std::make_pair(3u, false)) == 0);
      regions.Release(1, 2);
      CHECK_FALSE(regions.IsActionPressed(3));
      CHECK(std::ranges::count(log.events, std::make_pair(3u, false)) == 1);
   }

   SUBCASE("Same finger id on different touch devices are different fingers")
   {
      regions.Press(1, 7, 80.f, 60.f);
      regions.Press(2, 7, 80.f, 60.f);
      regions.Release(1, 7);
      CHECK(regions.IsActionPressed(3));
      regions.Release(2, 7);
      CHECK_FALSE(regions.IsActionPressed(3));
   }

   SUBCASE("A new press of a held finger releases what it held (no stuck flipper)")
   {
      regions.Press(1, 1, 15.f, 60.f);
      regions.Press(1, 1, 80.f, 60.f);
      CHECK_FALSE(regions.IsActionPressed(1));
      CHECK_FALSE(regions.IsActionPressed(2));
      CHECK(regions.IsActionPressed(3));
   }

   SUBCASE("Changing the layout or ReleaseAll releases every held action")
   {
      regions.Press(1, 1, 15.f, 60.f);
      regions.Press(1, 2, 80.f, 60.f);
      regions.SetRegions({ { MakeRect(0, 0, 100, 100), 9, "All" } });
      CHECK_FALSE(regions.IsActionPressed(1));
      CHECK_FALSE(regions.IsActionPressed(2));
      CHECK_FALSE(regions.IsActionPressed(3));
      CHECK(std::ranges::count_if(log.events, [](const auto& e) { return !e.second; }) == 3);
      regions.Press(1, 3, 50.f, 50.f);
      CHECK(regions.IsActionPressed(9));
      regions.ReleaseAll();
      CHECK_FALSE(regions.IsActionPressed(9));
      regions.ReleaseAll(); // idempotent
      CHECK(log.events.back() == std::make_pair(9u, false));
   }
}

TEST_CASE("Upstream merge 8e216d8c: PushTouchEvent keeps the fork's closing-menu guard and upstream's release-first handling")
{
   const std::string cpp = ReadRepoFile("src/input/InputManager.cpp");
   const std::string push = FunctionBody(cpp, "void InputManager::PushTouchEvent(uint64_t touchId, uint64_t fingerId, float relativeX, float relativeY, bool isPressed)");
   REQUIRE_FALSE(push.empty());

   SUBCASE("Merged source: release first, then the fork guard on open or closing menus")
   {
      const std::size_t release = push.find("   if (!isPressed)\n   {\n      m_touchRegions.Release(touchId, fingerId);\n      return;\n   }\n");
      const std::size_t guard = push.find("   if (m_player->m_liveUI && (m_player->m_liveUI->IsOpened() || m_player->m_liveUI->IsInGameUISessionActive()))\n      return;\n");
      const std::size_t press = push.find("m_touchRegions.Press(touchId, fingerId, u * 100.f, v * 100.f);");
      REQUIRE(release != std::string::npos);
      REQUIRE(guard != std::string::npos);
      REQUIRE(press != std::string::npos);
      CHECK(release < guard);
      CHECK(guard < press);
      // The upstream-only guard (no closing state) and the old fork 'isPressed &&' form are both gone.
      CHECK(push.find("if (m_player->m_liveUI && m_player->m_liveUI->IsOpened())\n") == std::string::npos);
      CHECK(push.find("isPressed && m_player->m_liveUI") == std::string::npos);
      CHECK(CountOccurrences(push, "IsInGameUISessionActive()") == 1);
      CHECK(cpp.find("SetTouchLayout(static_cast<TouchLayout>(m_appSettings.GetPlayer_TouchLayout()));") != std::string::npos);
      CHECK(cpp.find("void InputManager::SetTouchLayout(TouchLayout layout)") != std::string::npos);
      const std::string header = ReadRepoFile("src/input/InputManager.h");
      CHECK(header.find("void SetTouchLayout(TouchLayout layout);") != std::string::npos);
   }

   SUBCASE("Gate model: releases always apply, presses wait for the menu to be fully closed")
   {
      TouchGate gate;
      CHECK(PushTouch(gate, true) == TouchOutcome::Pressed);
      gate.menuOpened = true;
      CHECK(PushTouch(gate, true) == TouchOutcome::Dropped);
      CHECK(PushTouch(gate, false) == TouchOutcome::Released); // a flipper held when the menu opened is not stuck
      gate.menuOpened = false;
      gate.inGameUISessionActive = true; // closing animation still running
      CHECK(PushTouch(gate, true) == TouchOutcome::Dropped);
      CHECK(PushTouch(gate, false) == TouchOutcome::Released);
      gate.inGameUISessionActive = false;
      gate.startupFramesDone = false;
      CHECK(PushTouch(gate, true) == TouchOutcome::Dropped);
      CHECK(PushTouch(gate, false) == TouchOutcome::Released);
      gate.startupFramesDone = true;
      gate.isVR = true;
      CHECK(PushTouch(gate, true) == TouchOutcome::Dropped);
      gate.isVR = false;
      gate.frontendOrCapture = true;
      CHECK(PushTouch(gate, true) == TouchOutcome::Dropped);
      CHECK(PushTouch(gate, false) == TouchOutcome::Released);
   }

   SUBCASE("Touch settings: layout, overlay style and brightness are new player settings")
   {
      const std::string props = ReadRepoFile("src/core/Settings_properties.inl");
      CHECK(props.find("PropEnum(Player, TouchLayout, \"Touch Layout\"s,") != std::string::npos);
      CHECK(props.find("PropEnum(Player, TouchOverlayStyle, \"Overlay Style\"s,") != std::string::npos);
      CHECK(props.find("PropInt(Player, TouchOverlayBrightness, \"Overlay Brightness\"s, \"Brightness of the touch overlay\"s, 10, 200, 100);") != std::string::npos);
      // 025f70ae: the rendering mode override moved from Standalone to Player, next to the new Show Cabinet override.
      CHECK(props.find("PropEnumWithMin(Player, RenderingModeOverride,") != std::string::npos);
      CHECK(props.find("PropEnumWithMin(Standalone, RenderingModeOverride,") == std::string::npos);
      CHECK(props.find("PropEnum(Player, ShowCabinetOverride, \"Show Cabinet Override\"s,") != std::string::npos);
   }
}

TEST_CASE("Upstream merge 8e216d8c: INI strings keep quotes, whitespace and old quoted paths (f7c4b011, d6e28662, 7c6afeb4)")
{
   SUBCASE("Source holds the helpers the model copies")
   {
      const std::string store = ReadRepoFile("src/core/LayeredINIPropertyStore.cpp");
      CHECK(store.find("bool NeedsINIQuotes(const string& value) { return !value.empty() && (IsINIWhitespace(value.front()) || IsINIWhitespace(value.back()) || IsEncodedINIString(value)); }") != std::string::npos);
      CHECK(store.find("   if (inner.find('\"') == string::npos || NeedsINIQuotes(inner))\n      return inner;\n   return value;\n") != std::string::npos);
      CHECK(store.find("   std::ranges::replace(encoded, '\\n', ' ');\n   std::ranges::replace(encoded, '\\r', ' ');\n") != std::string::npos);
      CHECK(store.find("m_ini[prop->m_groupId][prop->m_propId] = EncodeINIString(m_stringValues[id.index].value);") != std::string::npos);
      CHECK(store.find("if (const string decodedValue = DecodeINIString(value);") != std::string::npos);
   }

   SUBCASE("Plain values are saved unchanged and round trip")
   {
      CHECK(ModelEncodeINIString("C:\\Tables") == "C:\\Tables");
      CHECK(ModelRoundTripINI("C:\\Tables") == "C:\\Tables");
      CHECK(ModelEncodeINIString("") == "");
   }

   SUBCASE("Surrounding whitespace survives the trimming reader")
   {
      CHECK(ModelEncodeINIString("  padded ") == "\"  padded \"");
      CHECK(ModelRoundTripINI("  padded ") == "  padded ");
      CHECK(ModelRoundTripINI("\ttab") == "\ttab");
   }

   SUBCASE("Old quoted command lines from earlier versions load unchanged")
   {
      const std::string editor = "\"C:\\Program Files\\Notepad++\\notepad++.exe\" \"{file}\"";
      CHECK(ModelDecodeINIString(editor) == editor);
      CHECK(ModelRoundTripINI(editor) == editor); // saved with an outer pair, loaded back exactly
   }

   SUBCASE("Hand-quoted single paths lose their outer quotes")
   {
      CHECK(ModelDecodeINIString("\"C:\\Tables\"") == "C:\\Tables");
      CHECK(ModelDecodeINIString("\"\"") == "");
      CHECK(ModelDecodeINIString("\"") == "\"");
   }

   SUBCASE("Line breaks are saved as spaces")
   {
      CHECK(ModelEncodeINIString("a\nb\r\nc") == "a b  c");
      CHECK(ModelRoundTripINI("line\n") == "line ");
   }
}

TEST_CASE("Upstream merge 8e216d8c: core.vbs accepts VP-PROC booleans and drops InStr from the timer (652330a8, 2129b2d1)")
{
   const std::string vbs = ReadRepoFile("src/scripts/core.vbs");

   SUBCASE("Source")
   {
      CHECK(vbs.find("state = Abs(ChgSol(ii, 1)) * pwmScale ' Abs: VP-PROC gives booleans, and True is -1") != std::string::npos);
      CHECK(vbs.find("CBool((Abs(ChgGI(ii, 1)) * pwmScale) >= 0.5)") != std::string::npos);
      CHECK(vbs.find("GICallback2 ChgGI(ii, 0), Abs(ChgGI(ii, 1)) * pwmScale") != std::string::npos);
      CHECK(vbs.find("Private mOpened ' For each switch, the last pass in which a pulse opened it") != std::string::npos);
      CHECK(vbs.find("mOpened.Item(mQuecopy) = mNow") != std::string::npos);
      CHECK(vbs.find("If mOpened.Item(mQuecopy) <> mNow Then") != std::string::npos);
      CHECK(vbs.find("If InStr(opened, \"|\" & mQuecopy & \"|\") = 0 Then") == std::string::npos);
   }

   SUBCASE("Solenoid state model: True (-1) is on, False (0) is off, PWM values unchanged")
   {
      CHECK(SolenoidOn(-1., 1., false));
      CHECK(SolenoidOn(-1., 1., true));
      CHECK_FALSE(SolenoidOn(0., 1., false));
      CHECK_FALSE(SolenoidOn(0., 1., true));
      CHECK(SolenoidState(-1., 1. / 255.) == doctest::Approx(1. / 255.));
      CHECK(SolenoidOn(128., 1. / 255., false));
      CHECK_FALSE(SolenoidOn(127., 1. / 255., false));
      CHECK(SolenoidOn(1., 1. / 255., true));
   }
}

TEST_CASE("Upstream merge 8e216d8c: plunger, PinMAME, renderer and AlphaDMD fixes came in")
{
   SUBCASE("Plunger without mech plunger returns to rest after Fire (6329a764)")
   {
      const std::string plunger = ReadRepoFile("src/physics/hitplunger.cpp");
      CHECK(plunger.find("const float mech = !isMech ? 0.f : plungerHandler ? plungerHandler->GetPosition(m_restPos) : m_restPos;") != std::string::npos);
      CHECK(plunger.find("   else if (isMech)\n   {\n      // Normal mode") == std::string::npos);
      CHECK(PlungerSyncTarget(false, true, 0.7f, 0.16f) == doctest::Approx(0.f));
      CHECK(PlungerSyncTarget(false, false, 0.7f, 0.16f) == doctest::Approx(0.f));
      CHECK(PlungerSyncTarget(true, true, 0.7f, 0.16f) == doctest::Approx(0.7f));
      CHECK(PlungerSyncTarget(true, false, 0.7f, 0.16f) == doctest::Approx(0.16f));
   }

   SUBCASE("PinMAME device mode re-applied after PinmameSetConfig (2af24dd5) and pin bumped")
   {
      const std::string controller = ReadRepoFile("plugins/pinmame/Controller.cpp");
      const std::size_t cheat = controller.find("   PinmameSetCheat(m_cheat);\n   PinmameSetSolenoidMask(2, m_deviceMode);\n");
      CHECK(cheat != std::string::npos);
      const std::string config = ReadRepoFile("platforms/config.sh");
      CHECK(config.find("PINMAME_SHA=3fe92b8ff62edc7e762a7db99dde77c6ad450f66\n") != std::string::npos); // bumped again by upstream 46cea7b8, then e71d05dd
      CHECK(config.find("PINMAME_SHA=f8e491dfc574fb4c13facf0fc5ac1f6938db44c2") == std::string::npos);
      CHECK(CountOccurrences(config, "PINMAME_SHA=") == 1);
   }

   SUBCASE("Renderer: visual nudge only with static prepass (7b5f5dda), light inserts after opaques (8e216d8c)")
   {
      const std::string view = ReadRepoFile("src/renderer/RenderView.cpp");
      CHECK(view.find("IsUsingStaticPrepass() && r->m_visualNudgeStrength > 0.0f") != std::string::npos);
      CHECK(view.find("!m_disableStaticPrepass && r->m_visualNudgeStrength > 0.0f") == std::string::npos);
      const std::string command = ReadRepoFile("src/renderer/RenderCommand.h");
      CHECK(command.find("bool IsAfterOpaques() const { return m_isAfterOpaques; }") != std::string::npos);
      const std::string pass = ReadRepoFile("src/renderer/RenderPass.cpp");
      CHECK(pass.find("if (r1->IsAfterOpaques() != r2->IsAfterOpaques())") != std::string::npos);
      CHECK(pass.find("isInsertLightmap") == std::string::npos);
   }

   SUBCASE("New upstream files are wired into the fork projects")
   {
      const std::string items = ReadRepoFile("make/vpx-core.vcxitems");
      CHECK(CountOccurrences(items, "src/ui/live/editor/BlueprintExport.cpp\"") == 1);
      CHECK(CountOccurrences(items, "src/input/TouchRegions.h\"") == 1);
      const std::string cmake = ReadRepoFile("make/CMakeLists_sources.txt");
      CHECK(cmake.find("src/ui/live/editor/BlueprintExport.cpp") != std::string::npos);
      const std::string tests = ReadRepoFile("make/CMakeLists_test.txt");
      CHECK(tests.find("tests/input/test-touchregions.cpp") != std::string::npos);
      CHECK(tests.find("tests/core/test-upstream-merge.cpp") != std::string::npos);
      const std::string testProj = ReadRepoFile("make/vpx-test.vcxproj");
      CHECK(testProj.find("tests/input/test-touchregions.cpp") != std::string::npos);
      CHECK(testProj.find("<ClCompile Include=\"../../tests/core/test-upstream-merge.cpp\">") != std::string::npos);
   }
}

TEST_CASE("Upstream merge 8e216d8c: fork customizations survive the merge")
{
   SUBCASE("No conflict markers left in the files both sides changed")
   {
      for (const char* file : { "src/input/InputManager.cpp", "src/input/InputManager.h", "src/renderer/Window.cpp", "src/renderer/Window.h", "src/ui/live/LiveUI.cpp",
              "src/ui/live/LiveUI.h", "src/core/player.cpp", "src/core/Settings_properties.inl", "src/core/ScriptGlobalTable.cpp", "src/input/SDLInputHandler.h",
              "src/ui/live/frontend/FrontendUI.cpp", "src/ui/live/ingameui/InGameUIDesktopRenderer.cpp", "make/vpx-core.vcxitems", "make/vpx-test.vcxproj", "README.md" })
      {
         const std::string text = ReadRepoFile(file);
         INFO(file);
         CHECK(text.find("\n<<<<<<< ") == std::string::npos);
         CHECK(text.find("\n>>>>>>> ") == std::string::npos);
      }
   }

   SUBCASE("Install loading screen and its input lock")
   {
      const std::string input = ReadRepoFile("src/input/InputManager.cpp");
      CHECK(input.find("m_player->m_liveUI->IsUpdateInstallBlockingInput()") != std::string::npos);
      CHECK(input.find("m_player->m_liveUI->OnUpdateInstallOverlayInput(input);") != std::string::npos);
      const std::string liveH = ReadRepoFile("src/ui/live/LiveUI.h");
      CHECK(liveH.find("#include \"utils/UpdateInstallFlow.h\"") != std::string::npos);
      CHECK(liveH.find("bool IsUpdatePromptOpen() const { return m_updatePromptOpen || IsUpdateInstallBlockingInput(); }") != std::string::npos);
      CHECK(liveH.find("VPX::UpdateInstall::InstallFlow m_updateInstallFlow;") != std::string::npos);
      // Upstream additions to LiveUI.h are there too.
      CHECK(liveH.find("void SetTouchOverlayStyle(TouchOverlayStyle style) { m_touchOverlayStyle = style; }") != std::string::npos);
      CHECK(liveH.find("bool RenderAncillaryFrontend(VPXWindowId window, float width, float height, const Matrix3D &outputTransform, bool linearOutput);") != std::string::npos);
      const std::string live = ReadRepoFile("src/ui/live/LiveUI.cpp");
      CHECK(live.find("bool LiveUI::BeginUpdateInstall(VPX::GitHubUpdater::InstallMode mode)") != std::string::npos);
      CHECK(live.find("void LiveUI::RenderUpdateInstallOverlay()") != std::string::npos);
      CHECK(live.find("void LiveUI::UpdateAutoUpdaterUI()") != std::string::npos);
      const std::string ingame = ReadRepoFile("src/ui/live/ingameui/InGameUI.cpp");
      CHECK(ingame.find("m_player->m_liveUI->IsUpdateInstallBlockingInput()") != std::string::npos);
      CHECK(ingame.find("void InGameUI::OpenUpdateInstallModePrompt(const string& releaseTag)") != std::string::npos);
      const std::filesystem::path root = FindRepoRoot();
      for (const char* file : { "src/utils/GitHubUpdater.cpp", "src/utils/GitHubUpdater.h", "src/utils/UpdateInstallFlow.cpp", "src/utils/UpdateInstallFlow.h" })
         CHECK_MESSAGE(std::filesystem::exists(root / file), file);
   }

   SUBCASE("Window title keeps the fork version")
   {
      const std::string window = ReadRepoFile("src/renderer/Window.cpp");
      CHECK(window.find("#include \"utils/ForkVersionDisplay.h\"") != std::string::npos);
      const std::string version = VPX::GetForkVersionShort();
      REQUIRE_FALSE(version.empty());
      CHECK(VPX::FormatForkVersionShort("v10.9.0-nh.19", 1234, "abcd123") == "v10.9.0-nh.19");
      CHECK(VPX::FormatDocumentWindowTitle("table.vpx", true, "Visual Pinball X", "v10.9.0-nh.19", 0, "") == "table.vpx* - Visual Pinball X v10.9.0-nh.19");
      CHECK(VPX::FormatDocumentWindowTitle("table.vpx", true, "Visual Pinball X", version, 0, "") == "table.vpx* - Visual Pinball X " + version);
   }

   SUBCASE("README stays fork-only")
   {
      const std::string readme = ReadRepoFile("README.md");
      CHECK(readme.find("# Visual Pinball (Unofficial Fork)") != std::string::npos);
      CHECK(readme.find("This is the official repository.") == std::string::npos);
      CHECK(readme.find("# Visual Pinball\n\n*An open source pinball table editor and simulator.*") == std::string::npos);
      CHECK(readme.find("Nick") == std::string::npos);
      CHECK(readme.find("Hustak") == std::string::npos);
   }
}

// ---------------------------------------------------------------------------------------------------------------------
// Upstream merge 3c0fa80d (22 commits after 8e216d8c): shared output windows kept alive across sessions, keyboard hook
// crash fix during shutdown, idle frontend screensaver, 2 channel audio routing, PinMAME update, POV export.
// ---------------------------------------------------------------------------------------------------------------------

namespace
{

// Model of the merged Window::Configuration comparison (operator== = default): any field change, including the fork's
// display override, makes Window::Configure re-apply the layout of the shared window.
struct WindowConfigModel
{
   std::string display;
   int fullScreen = 0;
   int width = 0;
   int height = 0;
   bool forceWindowed = false;
   std::string overrideDisplay;
   bool operator==(const WindowConfigModel&) const = default;
};

WindowConfigModel ReadConfigModel(const std::string& configuredDisplay, int fullScreen, int width, int height, bool forceWindowed, const std::string& overrideDisplay)
{
   WindowConfigModel c;
   c.overrideDisplay = overrideDisplay;
   c.display = overrideDisplay.empty() ? configuredDisplay : overrideDisplay;
   c.fullScreen = fullScreen;
   c.width = width;
   c.height = height;
   c.forceWindowed = forceWindowed;
   return c;
}

enum class WndMode
{
   Windowed = 0,
   ExclusiveFullscreen = 1,
   BorderlessFullscreen = 2,
};

// Model of the merged Window::ResolveLayout mode selection (desktop build).
WndMode ResolveModeModel(bool isMobile, bool forceWindowed, int fullScreen, const std::string& overrideDisplay)
{
   WndMode mode = isMobile ? WndMode::BorderlessFullscreen : forceWindowed ? WndMode::Windowed : static_cast<WndMode>(fullScreen);
   if (!overrideDisplay.empty() && mode == WndMode::ExclusiveFullscreen)
      mode = WndMode::BorderlessFullscreen;
   return mode;
}

// Model of the merged saved position restore condition (the saved position belongs to the output's own display).
bool RestoresSavedPosition(const std::string& overrideDisplay, int width, int height, int displayWidth, int displayHeight)
{
   return overrideDisplay.empty() && (height != displayHeight || width != displayWidth);
}

// Model of the fork's frontend rule kept in Player::SetupAncillaryOutputs.
enum class OutMode
{
   Disabled = 0,
   Embedded = 1,
   Window = 2,
};
OutMode AncillaryTargetMode(OutMode configured, bool frontend, bool separateFrontendDisplay, const std::string& mainDisplayId, const std::string& ancillaryDisplayId)
{
   if (frontend && separateFrontendDisplay && configured == OutMode::Window && !mainDisplayId.empty() && ancillaryDisplayId == mainDisplayId)
      return OutMode::Disabled;
   return configured;
}

struct DisplayRect
{
   int left, top, width, height;
};
// Copy of the fork's Window::GetVirtualDesktopBounds union (the source check verifies the same lines).
std::array<int, 4> VirtualBoundsModel(const std::vector<DisplayRect>& displays)
{
   std::array<int, 4> b { 0, 0, 0, 0 };
   bool hasBounds = false;
   for (const DisplayRect& d : displays)
   {
      const int right = d.left + d.width;
      const int bottom = d.top + d.height;
      if (!hasBounds)
      {
         b = { d.left, d.top, d.width, d.height };
         hasBounds = true;
      }
      else
      {
         const int minX = std::min(b[0], d.left);
         const int minY = std::min(b[1], d.top);
         const int maxX = std::max(b[0] + b[2], right);
         const int maxY = std::max(b[1] + b[3], bottom);
         b = { minX, minY, maxX - minX, maxY - minY };
      }
   }
   return b;
}

// SoundPlayer after upstream eaea2bc2: rear/front fade for the 2 channel configurations.
enum class Snd2Ch
{
   Front,
   Rear,
};
float RearFrontFadeModel(Snd2Ch config, int outputChannels) { return config == Snd2Ch::Front ? 1.f : (outputChannels == 8 ? 0.f : -1.f); }

} // namespace

TEST_CASE("Upstream merge 3c0fa80d: shared output windows keep the fork display override, titles and placement")
{
   const std::string wcpp = ReadRepoFile("src/renderer/Window.cpp");
   const std::string wh = ReadRepoFile("src/renderer/Window.h");

   SUBCASE("Upstream shared window API came in (8e7882d4, 4392a7fa)")
   {
      CHECK(wh.find("static void ShutdownSharedWindows();") != std::string::npos);
      CHECK(wh.find("static Window* GetShared(VPXWindowId windowId);") != std::string::npos);
      CHECK(wh.find("Window* m_window = nullptr; // Shared application window (owned by Window::GetOrCreate)") != std::string::npos);
      CHECK(wh.find("std::unique_ptr<Window> m_window") == std::string::npos);
      CHECK(wcpp.find("void RenderOutput::UpdateWindowRegistration()") != std::string::npos);
      CHECK(wcpp.find("std::array<std::unique_ptr<Window>, VPXWINDOW_Topper + 1> s_sharedWindows;") != std::string::npos);
      const std::string app = ReadRepoFile("src/core/VPApp.cpp");
      CHECK(app.find("VPX::Window::ShutdownSharedWindows();") != std::string::npos);
      const std::string editor = ReadRepoFile("src/ui/win/WinEditor.cpp");
      CHECK(editor.find("VPX::Window::ShutdownSharedWindows();") != std::string::npos);
      CHECK(editor.find("#include \"utils/ForkVersionDisplay.h\"") != std::string::npos);
   }

   SUBCASE("The fork display override is threaded through creation and reconfiguration")
   {
      CHECK(wh.find("bool forceWindowed = false, bool reapplyLayout = false, const string& overrideDisplay = string());") != std::string::npos);
      CHECK(wh.find("bool Configure(const Settings& settings, bool allowOversized = false, int overridePixelWidth = 0, int overridePixelHeight = 0, bool forceWindowed = false, bool reapplyLayout = false,\n      const string& overrideDisplay = string());") != std::string::npos);
      CHECK(wh.find("bool forceWindowed = false, const string& overrideDisplay = string()); // OS Window") != std::string::npos);
      CHECK(wh.find("      string overrideDisplay; // Display override (frontend on its own screen), empty when the configured display is used\n\n      bool operator==(const Configuration&) const = default;") != std::string::npos);
      CHECK(wcpp.find("slot = std::make_unique<Window>(title, settings, windowId, allowOversized, overridePixelWidth, overridePixelHeight, forceWindowed, overrideDisplay);") != std::string::npos);
      CHECK(wcpp.find("slot->Configure(settings, allowOversized, overridePixelWidth, overridePixelHeight, forceWindowed, reapplyLayout, overrideDisplay);") != std::string::npos);
      CHECK(CountOccurrences(wcpp, "ReadConfiguration(settings, m_windowId, allowOversized, overridePixelWidth, overridePixelHeight, forceWindowed, overrideDisplay);") == 2);
      CHECK(wcpp.find("configuration.display = overrideDisplay.empty() ? settings.GetWindow_Display((int)windowId) : overrideDisplay;") != std::string::npos);
      CHECK(wcpp.find("if (!configuration.overrideDisplay.empty() && layout.windowMode == WindowMode::ExclusiveFullscreen)\n      layout.windowMode = WindowMode::BorderlessFullscreen;") != std::string::npos);
      CHECK(wcpp.find("if (configuration.overrideDisplay.empty() && ((layout.height != layout.display.videomode.height) || (layout.width != layout.display.videomode.width)))") != std::string::npos);
   }

   SUBCASE("Fork titles, pixel density and virtual desktop bounds are kept")
   {
      CHECK(wcpp.find("#include \"utils/ForkVersionDisplay.h\"") != std::string::npos);
      CHECK(wcpp.find("m_window = Window::GetOrCreate(VPX::GetWindowTitle(m_windowId == VPXWindowId::VPXWINDOW_Playfield ? \"Visual Pinball X\"sv") != std::string::npos);
      CHECK(wcpp.find("\"Visual Pinball Player\"s") == std::string::npos);
      CHECK(wcpp.find("if (const float density = SDL_GetWindowPixelDensity(m_nwnd); density > 0.f)\n      m_pixelDensity = density;") != std::string::npos);
      CHECK(wcpp.find("SDL_Rect Window::GetVirtualDesktopBounds()") != std::string::npos);
      CHECK(wcpp.find("const int maxX = std::max(virtualBounds.x + virtualBounds.w, right);") != std::string::npos);
      CHECK(wh.find("static SDL_Rect GetVirtualDesktopBounds();") != std::string::npos);
      const std::string rd = ReadRepoFile("src/renderer/RenderDevice.cpp");
      CHECK(rd.find("VPX::Window* desktopWnd = VPX::Window::GetOrCreate(\n         VPX::GetWindowTitle(\"Visual Pinball Desktop Display\"), g_settingsService.GetActiveSettings(), VPXWindowId::VPXWINDOW_Playfield, false, 0, 0, false, true);") != std::string::npos);
      CHECK(rd.find("delete m_outputWnd[1];") == std::string::npos); // the shared window outlives the render device
   }

   SUBCASE("Configuration model: a changed override reconfigures, an unchanged one is a no-op")
   {
      const WindowConfigModel play = ReadConfigModel("DISPLAY1", 1, 1920, 1080, false, "");
      const WindowConfigModel frontend = ReadConfigModel("DISPLAY1", 1, 1920, 1080, false, "DISPLAY2");
      CHECK(play == ReadConfigModel("DISPLAY1", 1, 1920, 1080, false, ""));
      CHECK_FALSE(play == frontend);
      CHECK(frontend.display == "DISPLAY2");
      CHECK(play.display == "DISPLAY1");
      // Same display reached either way is still a different configuration (the override changes mode and placement rules)
      CHECK_FALSE(ReadConfigModel("DISPLAY2", 1, 1920, 1080, false, "") == ReadConfigModel("DISPLAY1", 1, 1920, 1080, false, "DISPLAY2"));
      CHECK(frontend == ReadConfigModel("OTHER", 1, 1920, 1080, false, "DISPLAY2")); // while overridden, the configured display does not matter
   }

   SUBCASE("Mode model: override never uses the exclusive mode of another display")
   {
      CHECK(ResolveModeModel(false, false, 1, "") == WndMode::ExclusiveFullscreen);
      CHECK(ResolveModeModel(false, false, 1, "DISPLAY2") == WndMode::BorderlessFullscreen);
      CHECK(ResolveModeModel(false, false, 2, "DISPLAY2") == WndMode::BorderlessFullscreen);
      CHECK(ResolveModeModel(false, false, 0, "DISPLAY2") == WndMode::Windowed);
      CHECK(ResolveModeModel(false, true, 1, "DISPLAY2") == WndMode::Windowed);
      CHECK(ResolveModeModel(true, false, 0, "") == WndMode::BorderlessFullscreen);
      CHECK(RestoresSavedPosition("", 800, 600, 1920, 1080));
      CHECK_FALSE(RestoresSavedPosition("DISPLAY2", 800, 600, 1920, 1080));
      CHECK_FALSE(RestoresSavedPosition("", 1920, 1080, 1920, 1080));
   }

   SUBCASE("Virtual desktop bounds model")
   {
      CHECK(VirtualBoundsModel({}) == std::array<int, 4> { 0, 0, 0, 0 });
      CHECK(VirtualBoundsModel({ { 0, 0, 1920, 1080 } }) == std::array<int, 4> { 0, 0, 1920, 1080 });
      CHECK(VirtualBoundsModel({ { 0, 0, 1920, 1080 }, { 1920, 0, 1080, 1920 } }) == std::array<int, 4> { 0, 0, 3000, 1920 });
      CHECK(VirtualBoundsModel({ { 0, 0, 1920, 1080 }, { -1280, -200, 1280, 1024 } }) == std::array<int, 4> { -1280, -200, 3200, 1280 });
   }
}

TEST_CASE("Upstream merge 3c0fa80d: player sessions use shared windows and keep the fork frontend placement")
{
   const std::string player = ReadRepoFile("src/core/player.cpp");
   const std::string header = ReadRepoFile("src/core/player.h");

   SUBCASE("Playfield window: shared, fork title, frontend display override, capture hiding, tray icon")
   {
      const std::size_t create = player.find("m_playfieldWnd = VPX::Window::GetOrCreate(\n            VPX::GetWindowTitle(\"Visual Pinball X\"), settings, VPXWindowId::VPXWINDOW_Playfield, false, 0, 0, false, true, frontendDisplayOverride);");
      REQUIRE(create != std::string::npos);
      const std::size_t override = player.find("const string frontendDisplayOverride = (m_playMode == PlayMode::Frontend) ? ResolveFrontendDisplayId(settings) : string();");
      const std::size_t hide = player.find("if (m_captureOptions.hideWindows)\n            m_playfieldWnd->Show(false);");
      const std::size_t created = player.find("m_createdMainDisplayId = VPX::Window::GetDisplayConfig(effectiveDisplay).displayId;");
      const std::size_t tray = player.find("m_trayIcon.Create(std::move(trayCallbacks), IsUnattendedMode());");
      REQUIRE(override != std::string::npos);
      REQUIRE(hide != std::string::npos);
      REQUIRE(created != std::string::npos);
      REQUIRE(tray != std::string::npos);
      CHECK(override < create);
      CHECK(create < hide);
      CHECK(hide < created);
      CHECK(created < tray);
      CHECK(player.find("new VPX::Window(VPX::GetWindowTitle(\"Visual Pinball X\")") == std::string::npos);
      CHECK(player.find("\"Visual Pinball Player\"s") == std::string::npos);
   }

   SUBCASE("Ancillary outputs: upstream reconfiguration plus the fork frontend display rule")
   {
      const std::string setup = FunctionBody(player, "void Player::SetupAncillaryOutputs(bool reapplyWindowLayout)");
      REQUIRE_FALSE(setup.empty());
      CHECK(setup.find("if (m_playMode == PlayMode::Frontend && m_usingSeparateFrontendDisplay && targetMode == VPX::RenderOutput::OM_WINDOW && !m_createdMainDisplayId.empty())") != std::string::npos);
      // nh.27 (cabinet-aware output placement) passes the corrected display as an extra argument
      CHECK(setup.find("output.SetMode(settings, targetMode, false, false, reapplyWindowLayout, overrideDisplay);") != std::string::npos);
      CHECK(setup.find("AddWindow(") == std::string::npos);
      CHECK(setup.find("RemoveWindow(") == std::string::npos);
      CHECK(player.find("AncillaryOutputSettingsDiffer") == std::string::npos);
      CHECK(player.find("SetupAncillaryOutputs(true);") != std::string::npos);
      CHECK(player.find("SetupAncillaryOutputs(oldTable);") == std::string::npos);
      CHECK(player.find("SetupAncillaryOutputs(nullptr);") == std::string::npos);
      CHECK(header.find("void SetupAncillaryOutputs(bool reapplyWindowLayout = false);") != std::string::npos);
      CHECK(header.find("bool m_usingSeparateFrontendDisplay = false;") != std::string::npos);
      CHECK(header.find("SetupAncillaryOutputs(const PinTable *previousTable)") == std::string::npos);

      CHECK(AncillaryTargetMode(OutMode::Window, true, true, "DISPLAY2", "DISPLAY2") == OutMode::Disabled);
      CHECK(AncillaryTargetMode(OutMode::Window, true, true, "DISPLAY2", "DISPLAY3") == OutMode::Window);
      CHECK(AncillaryTargetMode(OutMode::Window, false, true, "DISPLAY2", "DISPLAY2") == OutMode::Window);
      CHECK(AncillaryTargetMode(OutMode::Window, true, false, "DISPLAY2", "DISPLAY2") == OutMode::Window);
      CHECK(AncillaryTargetMode(OutMode::Window, true, true, "", "") == OutMode::Window);
      CHECK(AncillaryTargetMode(OutMode::Embedded, true, true, "DISPLAY2", "DISPLAY2") == OutMode::Embedded);
   }

   SUBCASE("Session end and table transitions")
   {
      CHECK(player.find("   if (m_playfieldWnd->IsVROutput())\n      delete m_playfieldWnd;") != std::string::npos);
      const std::string transition = FunctionBody(player, "void Player::ApplyTableTransition(");
      REQUIRE_FALSE(transition.empty());
      const std::size_t logger = transition.find("Logger::SetActiveTable(m_playMode == PlayMode::Frontend ? std::filesystem::path {} : m_ptable->m_filename);");
      const std::size_t saver = transition.find("SDL_DisableScreenSaver(); // Leaving an idle frontend: the screens must stay on");
      CHECK(logger != std::string::npos);
      CHECK(saver != std::string::npos);
      CHECK(transition.find("SetupAncillaryOutputs();") != std::string::npos);
      CHECK(player.find("SDL_DisableScreenSaver(); // The frontend allows it again once idle") != std::string::npos);
      const std::string frontend = ReadRepoFile("src/ui/live/frontend/FrontendUI.cpp");
      CHECK(frontend.find("void FrontendUI::UpdateScreenSaver()") != std::string::npos);
      CHECK(frontend.find("constexpr uint32_t interactionHoldMs = 2 * 60 * 1000;") != std::string::npos);
   }
}

TEST_CASE("Upstream merge 3c0fa80d: keyboard hook no longer reads g_pplayer to chain (425175c9) and keeps the fork policy")
{
   const std::string input = ReadRepoFile("src/input/InputManager.cpp");
   const std::string hook = FunctionBody(input, "LRESULT CALLBACK InputManager::LowLevelKeyboardProc(");
   REQUIRE_FALSE(hook.empty());
   CHECK(hook.find("return CallNextHookEx(nullptr, nCode, wParam, lParam);") != std::string::npos);
   CHECK(hook.find("m_hKeyboardHook") == std::string::npos);
   CHECK(hook.find("if (VPX::ShouldSuppressWindowsKey(hookState))") != std::string::npos);
   CHECK(hook.find(".hasPlayer = (g_pplayer != nullptr),") != std::string::npos);

   SUBCASE("Policy: no player (shutdown) never suppresses, so the hook only chains")
   {
      VPX::WindowsKeyHookState state;
      state.nCodeIsAction = true;
      state.isKeyDownOrUp = true;
      state.isWindowsKey = true;
      state.isPlayfieldFocused = true;
      state.isPlayfieldForeground = true;
      state.hasPlayer = false;
      CHECK_FALSE(VPX::ShouldSuppressWindowsKey(state));
      state.hasPlayer = true;
      CHECK(VPX::ShouldSuppressWindowsKey(state));
      state.isInGameUIOpen = true;
      CHECK_FALSE(VPX::ShouldSuppressWindowsKey(state));
      state.isInGameUIOpen = false;
      state.isFrontendMode = true;
      CHECK_FALSE(VPX::ShouldSuppressWindowsKey(state));
      state.isFrontendMode = false;
      state.isPlayfieldForeground = false;
      CHECK_FALSE(VPX::ShouldSuppressWindowsKey(state));
      static_assert(!VPX::ShouldSuppressWindowsKey(VPX::WindowsKeyHookState {}));
   }
}

TEST_CASE("Upstream merge 3c0fa80d: other upstream changes and fork UI tweaks")
{
   SUBCASE("2 channel audio goes to the right speakers (eaea2bc2)")
   {
      const std::string sound = ReadRepoFile("src/audio/SoundPlayer.cpp");
      CHECK(sound.find("case SNDCFG_SND3D2CH: m_vpxMixNode->rearFrontFade = 1.f; break;") != std::string::npos);
      CHECK(sound.find("case SNDCFG_SND3DALLREAR: m_vpxMixNode->rearFrontFade = ma_node_get_output_channels(m_vpxMixNode.get(), 0) == 8 ? 0.f : -1.f; break;") != std::string::npos);
      CHECK(RearFrontFadeModel(Snd2Ch::Front, 2) == doctest::Approx(1.f));
      CHECK(RearFrontFadeModel(Snd2Ch::Front, 8) == doctest::Approx(1.f));
      CHECK(RearFrontFadeModel(Snd2Ch::Rear, 6) == doctest::Approx(-1.f));
      CHECK(RearFrontFadeModel(Snd2Ch::Rear, 8) == doctest::Approx(0.f));
   }

   SUBCASE("PinMAME pin bumped (46cea7b8) and POV export keeps table settings (fbec9b5c)")
   {
      const std::string config = ReadRepoFile("platforms/config.sh");
      CHECK(config.find("PINMAME_SHA=3fe92b8ff62edc7e762a7db99dde77c6ad450f66\n") != std::string::npos);
      CHECK(CountOccurrences(config, "PINMAME_SHA=") == 1);
      const std::string commands = ReadRepoFile("src/core/AppCommands.cpp");
      CHECK(commands.find("table->ExportBackdropPOV(table->GetSettingsFileName());") != std::string::npos);
      const std::string store = ReadRepoFile("src/core/LayeredINIPropertyStore.h");
      CHECK(store.find("bool IsDefined(PropertyRegistry::PropId propId) const;") != std::string::npos);
   }

   SUBCASE("Fork tooltip and plugin save notification are kept with the upstream string cleanup")
   {
      const std::string devices = ReadRepoFile("src/ui/live/ingameui/InputDevicePage.cpp");
      CHECK(devices.find("      tooltip = \"Also triggers \" + alsoTriggers.front();") != std::string::npos);
      CHECK(devices.find("tooltip += \"\\nAlso triggers \"") == std::string::npos);
      const std::string plugins = ReadRepoFile("src/ui/live/ingameui/PluginSettingsPage.cpp");
      CHECK(plugins.find("         NotifySaved();\n         m_player->m_liveUI->PushNotification('\\'' + m_sheet->name + \"' was saved\", 5000);") != std::string::npos);
   }

   SUBCASE("New upstream files are wired into the projects")
   {
      const std::string items = ReadRepoFile("make/vpx-core.vcxitems");
      CHECK(CountOccurrences(items, "src/ui/live/editor/script/ScriptAssist.cpp\"") == 1);
      CHECK(CountOccurrences(items, "src/ui/live/editor/script/ScriptAssist.h\"") == 1);
      const std::string tests = ReadRepoFile("make/CMakeLists_test.txt");
      CHECK(tests.find("tests/render/test-window.cpp") != std::string::npos);
      CHECK(tests.find("tests/ui/test-scriptanalysis.cpp") != std::string::npos);
      const std::string testProj = ReadRepoFile("make/vpx-test.vcxproj");
      CHECK(testProj.find("tests/render/test-window.cpp") != std::string::npos);
      CHECK(testProj.find("tests/misc/test-pintable.cpp") != std::string::npos);
   }

   SUBCASE("No conflict markers in the files both sides changed")
   {
      for (const char* file : { "src/core/player.cpp", "src/core/player.h", "src/input/InputManager.cpp", "src/renderer/RenderDevice.cpp", "src/renderer/Window.cpp",
              "src/renderer/Window.h", "src/ui/live/ingameui/InputDevicePage.cpp", "src/ui/live/ingameui/PluginSettingsPage.cpp", "src/ui/win/WinEditor.cpp",
              "src/core/VPApp.cpp", "src/core/AppCommands.cpp", "platforms/config.sh", "make/vpx-core.vcxitems", "README.md" })
      {
         const std::string text = ReadRepoFile(file);
         INFO(file);
         CHECK(text.find("\n<<<<<<< ") == std::string::npos);
         CHECK(text.find("\n>>>>>>> ") == std::string::npos);
      }
   }
}

namespace
{
// Mirror of PlungerSensor::GetHitVelocity's fire-situation gate after upstream eb2c5eb7: a release is only
// considered when the position dropped 0.1 p.u. below the apex AND lost at least half of the measured pull.
bool IsPlungerReleaseModel(float rawPosition, float releaseApexPu) { return !(rawPosition > releaseApexPu - 0.1f || rawPosition > 0.5f * releaseApexPu); }
// Mirror of PlungerSensor::HasPriorForwardMotion after upstream d0527d39: the apex of the previous 100ms window being
// clearly above the last 100ms apex means the plunger was already moving forward (a guided return, not a release).
bool HasPriorForwardMotionModel(float rawPosition, float releaseApexPu, float previousApexPu) { return previousApexPu > releaseApexPu + 0.25f * (releaseApexPu - rawPosition); }
}

TEST_CASE("Upstream merge f75db2f4: position-only plunger release fix, cursor persistence, fork features kept")
{
   SUBCASE("Plunger release needs half of the pull lost (eb2c5eb7), fork plunger code untouched")
   {
      const std::string plunger = ReadRepoFile("src/input/PlungerHandler.cpp");
      // Since upstream d0527d39 (merged in nh.22) the same gate lives in IsPositionHistoryRelease, written positively
      CHECK(plunger.find("return GetRawPosition() <= releaseApexPu - 0.1f && GetRawPosition() <= 0.5f * releaseApexPu;") != std::string::npos);
      CHECK(plunger.find("if (!IsPositionHistoryRelease() || HasPriorForwardMotion())") != std::string::npos);
      CHECK(plunger.find("bool PlungerSensor::IsReleaseInProgress() const { return IsPositionHistoryRelease() && !HasPriorForwardMotion(); }") != std::string::npos);
      // Guided return reaching the end of travel: already moving forward in the previous window, not a release
      CHECK(HasPriorForwardMotionModel(0.1f, 0.5f, 0.9f));
      // Free release from a held pull: the previous window apex is the same pull
      CHECK_FALSE(HasPriorForwardMotionModel(0.1f, 0.9f, 0.9f));
      CHECK_FALSE(HasPriorForwardMotionModel(0.1f, 0.9f, 0.95f));
      CHECK(CountOccurrences(plunger, "releaseApexPu - 0.1f") == 1);
      // Slow hand-guided return of a potentiometer plunger: 0.9 -> 0.75 crosses 0.1 p.u. but is not a release anymore
      CHECK_FALSE(IsPlungerReleaseModel(0.75f, 0.9f));
      CHECK_FALSE(IsPlungerReleaseModel(0.46f, 0.9f));
      // Free release from a full pull still fires
      CHECK(IsPlungerReleaseModel(0.2f, 0.9f));
      CHECK(IsPlungerReleaseModel(0.44f, 0.9f));
      // Small pulls: the 0.1 p.u. threshold still applies
      CHECK_FALSE(IsPlungerReleaseModel(0.05f, 0.12f));
      CHECK(IsPlungerReleaseModel(0.01f, 0.12f));
      const std::string tests = ReadRepoFile("make/CMakeLists_test.txt");
      CHECK(tests.find("tests/input/test-plunger-sensor.cpp") != std::string::npos);
      CHECK(ReadRepoFile("make/vpx-test.vcxproj").find("tests/input/test-plunger-sensor.cpp") != std::string::npos);
   }

   SUBCASE("Mouse cursor state persists across player sessions (f75db2f4) with the fork teardown kept")
   {
      const std::string player = ReadRepoFile("src/core/player.cpp");
      CHECK(player.find("bool persistedPlayerCursorVisible = false;") != std::string::npos);
      CHECK(player.find("persistedPlayerCursorVisible = SDL_CursorVisible();") != std::string::npos);
      CHECK(player.find("m_trayIcon.Destroy();") != std::string::npos);
      CHECK(player.find("void UpdatePlayerWindowTitle(Player *player, const bool force = false)") != std::string::npos);
      const std::string editor = ReadRepoFile("src/ui/win/WinEditor.cpp");
      CHECK(editor.find("   VPX::Window::ShutdownSharedWindows();\n   SDL_ShowCursor();") != std::string::npos);
   }

   SUBCASE("Tests never steal focus (0895f515) and BGFX sampler reuse (68e490e7, fe3258b2) merged")
   {
      CHECK(ReadRepoFile("tests/vpx-test.cpp").find("PreventFocusStealing();") != std::string::npos);
      CHECK(ReadRepoFile("src/renderer/Sampler.h").find("<<<<<<<") == std::string::npos);
   }

   SUBCASE("No conflict markers, fork table browser wiring intact")
   {
      for (const char* file : { "src/core/player.cpp", "src/input/PlungerHandler.cpp", "src/renderer/Sampler.cpp", "src/renderer/Sampler.h", "src/renderer/RenderDevice.h",
              "src/ui/win/WinEditor.cpp", "tests/vpx-test.cpp", "tests/render/test-window.cpp", "make/CMakeLists_test.txt", "make/vpx-test.vcxproj", "make/vpx-test.vcxproj.filters" })
      {
         INFO(file);
         const std::string text = ReadRepoFile(file);
         CHECK(text.find("<<<<<<< ") == std::string::npos);
         CHECK(text.find(">>>>>>> ") == std::string::npos);
      }
      CHECK(ReadRepoFile("make/CMakeLists_test.txt").find("tests/core/test-tableimport.cpp") != std::string::npos);
      CHECK(ReadRepoFile("make/vpx-test.vcxproj").find("tests/core/test-vpscatalog.cpp") != std::string::npos);
   }
}

TEST_CASE("Upstream merge 8fe515ec: edit mode cursor, startup flipper shortcuts, script revisions; fork window title and input routing kept")
{
   const std::string player = ReadRepoFile("src/core/player.cpp");
   SUBCASE("Edit modes always show the cursor (cc2a2321), cursor persistence kept")
   {
      CHECK(player.find("const bool editMode = m_playMode == PlayMode::EditPOV || m_playMode == PlayMode::LiveEdit || m_playMode == PlayMode::FullEdit;") != std::string::npos);
      CHECK(player.find("if (persistedPlayerCursorVisible || editMode)") != std::string::npos);
      CHECK(player.find("persistedPlayerCursorVisible = SDL_CursorVisible();") != std::string::npos);
   }
   SUBCASE("The fork window title helper is kept over the upstream title string (the only conflict)")
   {
      CHECK(player.find("player->m_playfieldWnd->SetTitle(VPX::GetDocumentWindowTitle(") != std::string::npos);
      CHECK(player.find("\"Visual Pinball Player\"s") == std::string::npos);
   }
   SUBCASE("Startup flipper shortcuts after texture loading (390c097e) and the button state sync (518f240d)")
   {
      const std::string session = ReadRepoFile("src/core/GameSession.cpp");
      CHECK(session.find("void GameSession::ApplyMirroring(Player &host)") != std::string::npos);
      CHECK(session.find("host.m_pininput.SyncButtonStates();") != std::string::npos);
      CHECK(ReadRepoFile("src/input/InputManager.cpp").find("void InputManager::SyncButtonStates()") != std::string::npos);
   }
   SUBCASE("PinMAME pin bumped (e71d05dd)")
   {
      const std::string config = ReadRepoFile("platforms/config.sh");
      CHECK(config.find("PINMAME_SHA=3fe92b8ff62edc7e762a7db99dde77c6ad450f66\n") != std::string::npos);
      CHECK(config.find("PINMAME_SHA=9821572f6c1ece729ca10cd6b4c981e482e5cfbb") == std::string::npos);
      CHECK(CountOccurrences(config, "PINMAME_SHA=") == 1);
   }
   SUBCASE("Table script revisions (8fe515ec)")
   {
      CHECK(ReadRepoFile("src/parts/pintable.h").find("uint64_t GetScriptRevision() const { return m_scriptRevision; }") != std::string::npos);
   }
   SUBCASE("Fork input routing survives the merge")
   {
      const std::string input = ReadRepoFile("src/input/InputManager.cpp");
      CHECK(input.find("const Layer top = VPX::InputLayers::TopLayer(layers);") != std::string::npos);
      CHECK(input.find("RouteToTableBrowser(id, isPressed, fromKeyboard);") != std::string::npos);
   }
   SUBCASE("No conflict markers")
   {
      for (const char* file : { "src/core/player.cpp", "src/core/GameSession.cpp", "src/input/InputManager.cpp", "src/parts/pintable.cpp", "src/ui/win/codeview.cpp",
              "tests/render/test-window.cpp" })
      {
         INFO(file);
         const std::string text = ReadRepoFile(file);
         CHECK(text.find("<<<<<<< ") == std::string::npos);
         CHECK(text.find(">>>>>>> ") == std::string::npos);
      }
   }
}

TEST_CASE("Upstream merge 3e34d0d5: string processing cleanups (2f9aae80), Wayland window placement; fork input device page kept")
{
   const std::string page = ReadRepoFile("src/ui/live/ingameui/InputDevicePage.cpp");
   SUBCASE("The only conflict (InputDevicePage.cpp): fork structure kept with the upstream literal cleanups")
   {
      CHECK(page.find("tooltip = \"Also triggers:\";") != std::string::npos);          // Fork: own tooltip, upstream: plain literal
      CHECK(page.find("tooltip += \"\\nAlso triggers:\";") == std::string::npos);
      CHECK(page.find("   if (m_layout != nullptr)\n   {\n      InGameUIPane pane;") != std::string::npos); // Fork: more header panes follow
      CHECK(page.find("pane.id = \"deviceLayout\";") != std::string::npos);
      CHECK(page.find("\"inputDeviceFilter\"s") != std::string::npos);                // Fork filter / live status panes kept
      CHECK(page.find("\"inputDeviceLiveStatus\"s") != std::string::npos);
      CHECK(page.find("label += '\\'';") != std::string::npos);
      CHECK(page.find("chord += \" and \";") != std::string::npos);
   }
   SUBCASE("Reused windows left to the compositor without window positioning (3e34d0d5)")
   {
      const std::string window = ReadRepoFile("src/renderer/Window.cpp");
      CHECK(window.find("(!reapplyLayout || !m_isPositioningSupported || IsLayoutCurrent(layout))") != std::string::npos);
      CHECK(window.find("if (!m_isPositioningSupported && m_windowId != VPXWindowId::VPXWINDOW_Playfield && IsVisible())") != std::string::npos);
   }
   SUBCASE("No conflict markers")
   {
      for (const char* file : { "src/ui/live/ingameui/InputDevicePage.cpp", "src/ui/live/ingameui/StartupWizardPage.cpp", "src/ui/win/WinEditor.cpp", "src/renderer/Window.cpp" })
      {
         INFO(file);
         const std::string text = ReadRepoFile(file);
         CHECK(text.find("<<<<<<< ") == std::string::npos);
         CHECK(text.find(">>>>>>> ") == std::string::npos);
      }
   }
}

TEST_CASE("Upstream merge 9212b2d5: BGFX kept between player sessions, DOF frontend start, dependency bumps; fork sessions, exit and focus fixes kept")
{
   const std::string rd = ReadRepoFile("src/renderer/RenderDevice.cpp");
   const std::string rdh = ReadRepoFile("src/renderer/RenderDevice.h");
   SUBCASE("BGFX persistence (a4159626) came in: one render thread host, reuse check, shutdown before the shared windows go")
   {
      CHECK(rdh.find("static void ShutdownSharedBackend();") != std::string::npos);
      CHECK(rd.find("class RenderThreadHost final") != std::string::npos);
      CHECK(rd.find("const bool reuseBackend = s_bgfxAlive && keepBackendAlive && requestedType == s_bgfxRequestedType && init.swapChain.nwh != nullptr") != std::string::npos);
      CHECK(rd.find("const bool keepBackendAlive = !g_pplayer->IsVR();") != std::string::npos);
      CHECK(rd.find("bgfx::reset(init.reset, &init.swapChain);") != std::string::npos);
      CHECK(rd.find("m_renderThread = std::thread") == std::string::npos); // per-device render thread replaced by the shared host
      CHECK(rdh.find("m_renderThread;") == std::string::npos);
      const std::string app = ReadRepoFile("src/core/VPApp.cpp");
      const std::size_t appBackend = app.find("RenderDevice::ShutdownSharedBackend();");
      const std::size_t appWindows = app.find("VPX::Window::ShutdownSharedWindows();");
      REQUIRE(appBackend != std::string::npos);
      REQUIRE(appWindows != std::string::npos);
      CHECK(appBackend < appWindows);
      const std::string editor = ReadRepoFile("src/ui/win/WinEditor.cpp");
      const std::size_t edBackend = editor.find("RenderDevice::ShutdownSharedBackend();");
      const std::size_t edWindows = editor.find("VPX::Window::ShutdownSharedWindows();");
      REQUIRE(edBackend != std::string::npos);
      REQUIRE(edWindows != std::string::npos);
      CHECK(edBackend < edWindows);
      CHECK(editor.find("#include \"renderer/RenderDevice.h\"") != std::string::npos);
   }
   SUBCASE("Render thread handshake kept: the destructor waits for the loop to exit before freeing resources, then for the host job")
   {
      CHECK(rdh.find("std::binary_semaphore m_renderThreadStopped") != std::string::npos);
      CHECK(rd.find("rd->m_renderThreadStopped.release();") != std::string::npos);
      const std::string dtor = FunctionBody(rd, "RenderDevice::~RenderDevice()");
      REQUIRE(!dtor.empty());
      const std::size_t stopped = dtor.find("m_renderThreadStopped.acquire();");
      const std::size_t release = dtor.find("m_rendererInitialized.release();");
      const std::size_t wait = dtor.find("RenderThreadHost::Get().Wait();");
      REQUIRE(stopped != std::string::npos);
      REQUIRE(release != std::string::npos);
      REQUIRE(wait != std::string::npos);
      CHECK(stopped < release);
      CHECK(release < wait);
   }
   SUBCASE("In-place table switch keeps the player and its render device, so it never reaches the BGFX keep-alive path")
   {
      const std::string player = ReadRepoFile("src/core/player.cpp");
      CHECK(player.find("bool Player::CanSwitchTableInPlace(PinTable *const table, const PlayMode playMode, const VROverride vr) const") != std::string::npos);
      CHECK(player.find("bool Player::TryRecordInPlaceRestart(PinTable *const table, const PlayMode playMode, const VROverride vr)") != std::string::npos);
      CHECK(player.find("Table switch converted to in-place transition") != std::string::npos);
      // Shared windows keep the SDL video subsystem alive between sessions, so the native window handle BGFX is bound to survives
      CHECK(ReadRepoFile("src/renderer/Window.cpp").find("s_sharedWindowsRetainVideo = true;") != std::string::npos);
   }
   SUBCASE("Exit freeze fix (nh.43) kept: local PinMAME data paths, 'Returning to menu...' overlay, input dropped during switches")
   {
      CHECK(!ReadRepoFile("plugins/pinmame/PinMAMEDataPaths.h").empty());
      CHECK(ReadRepoFile("src/utils/TableTransitionGuard.h").find("static const char* Title() { return \"Returning to menu...\"; }") != std::string::npos);
      CHECK(ReadRepoFile("src/core/player.cpp").find("m_transitionFeedback.IsPending()") != std::string::npos);
      CHECK(ReadRepoFile("src/input/InputManager.h").find("Table transitions (Player::ApplyTableTransition)") != std::string::npos);
   }
   SUBCASE("Keyboard focus fix for background launchers (nh.51) and fork window titles kept")
   {
      const std::string player = ReadRepoFile("src/core/player.cpp");
      CHECK(player.find("VPX::WindowFocusClaim::") != std::string::npos);
      CHECK(!ReadRepoFile("src/utils/WindowFocusClaim.cpp").empty());
      CHECK(ReadRepoFile("src/renderer/Window.cpp").find("utils/ForkVersionDisplay.h") != std::string::npos);
      CHECK(rd.find("VPX::GetWindowTitle(\"Visual Pinball Desktop Display\")") != std::string::npos);
      CHECK(ReadRepoFile("src/core/VPApp.cpp").find("Startup foreground window belongs to pid") != std::string::npos);
   }
   SUBCASE("DOF starts listening before the table init when launched from the frontend (9212b2d5)")
   {
      const std::string dof = ReadRepoFile("plugins/dof/DOFPlugin.cpp");
      CHECK(dof.find("gameEnded = controllers->With([](const std::vector<ControllerDef>& items) { return !items.empty(); });") != std::string::npos);
      CHECK(dof.find("if (controllers->With([](const std::vector<ControllerDef>& items) { return items.empty(); }))") != std::string::npos);
      CHECK(dof.find("   gameEnded = true;\n   dofThread = nullptr;") == std::string::npos);
      // Plugins stay loaded across in-place switches, so the per-session game start / end events still bracket each table
      const std::string session = ReadRepoFile("src/core/GameSession.cpp");
      CHECK(session.find("host.m_pluginAPI.OnGameStart();") != std::string::npos);
      CHECK(session.find("host.m_pluginAPI.OnGameEnd();") != std::string::npos);
   }
   SUBCASE("Dependency bumps and CI runner change came in; fork release workflow and Pinball runner kept")
   {
      const std::string config = ReadRepoFile("platforms/config.sh");
      CHECK(config.find("PINMAME_SHA=3fe92b8ff62edc7e762a7db99dde77c6ad450f66\n") != std::string::npos);
      CHECK(config.find("LIBDOF_SHA=339cc2e8487dcaf2bcbd55ff7bd111160f5c4d4d\n") != std::string::npos);
      CHECK(config.find("LIBWINEVBS_SHA=66163c8d35725a4281ac03a40e1be03af8f0659b\n") != std::string::npos);
      CHECK(config.find("BGFX_CMAKE_VERSION=1.178.9709-628\n") != std::string::npos);
      CHECK(ReadRepoFile(".github/workflows/vpinball.yml").find("ubuntu-26.04") != std::string::npos); // context jobs still use it
      CHECK(ReadRepoFile(".github/workflows/vpinball.yml").find("ubuntu-24.04") != std::string::npos);
      CHECK(ReadRepoFile(".github/workflows/vpx-test.yml").find("matrix.os ") != std::string::npos);
      const std::string release = ReadRepoFile(".github/workflows/fork-release.yml");
      CHECK(release.find("self-hosted") != std::string::npos);
      CHECK(release.find("pinball") != std::string::npos);
   }
   SUBCASE("Reused window geometry is only skipped on iOS (cae3fa52b), Windows layout unchanged")
   {
      const std::string window = ReadRepoFile("src/renderer/Window.cpp");
      CHECK(window.find("const bool applyGeometry = !(g_isMobile && g_isIOS);") != std::string::npos);
   }
   SUBCASE("No conflict markers in the merged files")
   {
      for (const char* file : { ".github/workflows/vpinball.yml", ".github/workflows/vpx-test.yml", "platforms/config.sh", "plugins/dof/DOFPlugin.cpp",
              "plugins/b2s/B2SServer.cpp", "src/core/VPApp.cpp", "src/renderer/RenderDevice.cpp", "src/renderer/RenderDevice.h", "src/renderer/Window.cpp",
              "src/ui/win/WinEditor.cpp", "CHANGELOG.md" })
      {
         INFO(file);
         const std::string text = ReadRepoFile(file);
         CHECK(text.find("<<<<<<< ") == std::string::npos);
         CHECK(text.find(">>>>>>> ") == std::string::npos);
      }
   }
}
