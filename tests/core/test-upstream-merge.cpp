// license:GPLv3+

// Regression tests for the merges of upstream vpinball/vpinball master (60138bc76, e1e5aeae, 095a1844) into this fork.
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
   CHECK(config.find("PINMAME_SHA=ffbbda9950f9bfbc2e37e7113c93526a67e8fc80") != std::string::npos); // bumped again by upstream 9d16f007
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

TEST_CASE("Upstream merge 095a1844: dependency pins for PinMAME and libdof are bumped")
{
   const std::string config = ReadRepoFile("platforms/config.sh");

   SUBCASE("PinMAME moves to ffbbda99 (upstream 9d16f007, fix #4869)")
   {
      CHECK(config.find("PINMAME_SHA=ffbbda9950f9bfbc2e37e7113c93526a67e8fc80\n") != std::string::npos);
      CHECK(config.find("PINMAME_SHA=1c95b352357629060b383d5d2cf4d1b288efe083") == std::string::npos);
      CHECK(CountOccurrences(config, "PINMAME_SHA=") == 1);
      // Related PinMAME data pins are untouched by this update.
      CHECK(config.find("PINMAME_MEMMAPS_SHA=62075eb72c6a6fbf158f9dc0b2e181a27417acd4") != std::string::npos);
      CHECK(config.find("PINMAME_GAMEDEFS_SHA=47f78fea24a3a8750984c1126454708956d3bf55") != std::string::npos);
   }

   SUBCASE("libdof moves to 6af75708 (upstream 36a7d964, mx and pinone updates)")
   {
      CHECK(config.find("LIBDOF_SHA=6af7570852ad5842a42c2d190c4bffc9bd072a4e\n") != std::string::npos);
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
      CHECK(rd.find("new VPX::Window(VPX::GetWindowTitle(\"Visual Pinball Desktop Display\"), g_settingsService.GetActiveSettings(), VPXWindowId::VPXWINDOW_Playfield)") != std::string::npos);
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

// Layout table from plugins/alphadmd/alphadmd.cpp after upstream 9d16f007.
const std::vector<AlphaLayout> kAlphaLayouts = {
   { 1, { 6, 6, 6, 6, 2, 2 } },
   { 2, { 7, 7, 7, 7 } },
   { 3, { 7, 7, 7, 7, 2, 2 } },
   { 4, { 4, 4, 4, 4, 4, 4, 2, 2 } },
   { 5, { 16, 16, 7 } },
   { 6, { 16, 16 } },
   { 7, { 20, 20 } },
   { 8, { 7, 7, 2, 2, 12 } },
   { 9, { 8, 16, 16 } },
   { 10, { 7, 4, 16, 16 } },
   { 11, { 7, 7, 7, 7, 2, 2, 2, 2, 2 } },
   { 12, { 6, 6, 6, 6, 2, 2, 6 } },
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
      CHECK(dmd.find("{ DmdLayouts::Layout_1x7_2x16, 3, 8, 16, 16 }, // Police Force (7 digit display reported with a leading unused digit)") != std::string::npos);
      CHECK(dmd.find("for (size_t i = 1; i < std::size(layouts); i++)") != std::string::npos);
      CHECK(dmd.find("if (nDisplays > selectedSources.size() || nDisplays <= matchedDisplays)") != std::string::npos);
      CHECK(dmd.find("match = static_cast<int>(selectedSources[j].nElements) < largest;") != std::string::npos);
      CHECK(dmd.find("if (totalElements > 128) // Size of the segment buffers (CORE_SEGCOUNT in PinMAME)") != std::string::npos);
      CHECK(dmd.find("DrawDisplay(68, 1, lum, selectedSources[0], false, 1);") != std::string::npos);
      CHECK(dmd.find("lum += 16 * firstElement;") != std::string::npos);
      CHECK(dmd.find("for (unsigned int i = firstElement; i < segSrc.nElements; i++)") != std::string::npos);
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
      CHECK(MatchAlphaLayout({ 8, 16, 16 }) == 9); // Police Force
      CHECK(MatchAlphaLayout({ 7, 7, 2, 2, 12 }) == 8); // Hyperball
      CHECK(MatchAlphaLayout({ 7, 4, 16, 16 }) == 10); // Riverboat Gambler
      CHECK(MatchAlphaLayout({ 6, 6, 6, 6, 2, 2, 6 }) == 12); // Black Hole, Haunted House, Eclipse
      CHECK(MatchAlphaLayout({ 7, 7, 7, 7, 2, 2, 2, 2, 2 }) == 11); // Medusa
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
