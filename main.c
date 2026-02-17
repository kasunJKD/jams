#include "raylib/build-web/raylib/include/raylib.h"

#ifdef PLATFORM_WEB
    #include <emscripten/emscripten.h>
#endif

// --- GAME VIRTUAL RESOLUTION ---
#define GAME_W 640
#define GAME_H 360

// --- TILE / MAP CONFIG ---
#define TILE_SIZE 16
#define SCREEN_TILES_X 40   // 640 / 16 = 40 (one screen worth)
#define SCREEN_TILES_Y 22   // 352 / 16 = 22 (closest fit in 360)
#define MAX_PLATFORMS 2048

// --- MAP COLORS (what you paint in Aseprite at full res) ---
#define COL_GROUND  (Color){ 34, 32, 52, 255 }
#define COL_WALL    (Color){ 217, 160, 102, 255 }
#define COL_PLAYER  (Color){ 0, 255, 0, 255 }

// --- SCREENS ---
typedef enum {
    SCREEN_START,
    SCREEN_GAME,
    SCREEN_PAUSE,
    SCREEN_SETTINGS,
    SCREEN_GAMEOVER
} GameScreen;

typedef struct {
    Rectangle rect;
    int type;  // 0 = ground, 1 = wall
} Platform;

typedef struct {
    Vector2 pos;
    Vector2 vel;
    float speed;
    float gravity;
    float jumpForce;
    bool grounded;
    int width;
    int height;
} Player;

typedef struct {
    int currentScreenX;
    int currentScreenY;
} GameCamera;

typedef struct {
    GameScreen screen;
    GameScreen prevScreen;

    Image mapImage;
    Color* mapPixels;
    bool mapLoaded;

    Platform platforms[MAX_PLATFORMS];
    int platformCount;

    Texture2D texGround;
    Texture2D texWall;

    Player player;
    GameCamera cam;

    bool soundOn;
    int volume;

    RenderTexture2D target;
} State;

State state = { 0 };

bool ColorMatch(Color a, Color b)
{
    return (a.r == b.r && a.g == b.g && a.b == b.b);
}

Texture2D GenTileTexture(Color c1, Color c2, int size)
{
    Image img = GenImageColor(size, size, c1);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            if ((x + y) % 4 == 0) ImageDrawPixel(&img, x, y, c2);
    for (int x = 0; x < size; x++) ImageDrawPixel(&img, x, 0, c2);
    Texture2D tex = LoadTextureFromImage(img);
    UnloadImage(img);
    return tex;
}

// Sample the full-res image at tile intervals for one screen
void LoadScreenPlatforms(int scrX, int scrY)
{
    state.platformCount = 0;
    bool foundPlayer = false;

    if (!state.mapLoaded) return;

    // How many screens fit in the map
    int maxScrX = (state.mapImage.width / GAME_W) - 1;
    int maxScrY = (state.mapImage.height / GAME_H) - 1;
    if (maxScrX < 0) maxScrX = 0;
    if (maxScrY < 0) maxScrY = 0;
    if (scrX < 0) scrX = 0;
    if (scrY < 0) scrY = 0;
    if (scrX > maxScrX) scrX = maxScrX;
    if (scrY > maxScrY) scrY = maxScrY;

    // Pixel offset into the full-res image
    int pixelStartX = scrX * GAME_W;
    int pixelStartY = scrY * GAME_H;

    for (int ty = 0; ty < SCREEN_TILES_Y; ty++)
    {
        for (int tx = 0; tx < SCREEN_TILES_X; tx++)
        {
            // Sample center of each tile cell in the full-res image
            int sampleX = pixelStartX + tx * TILE_SIZE + TILE_SIZE / 2;
            int sampleY = pixelStartY + ty * TILE_SIZE + TILE_SIZE / 2;

            if (sampleX >= state.mapImage.width || sampleY >= state.mapImage.height) continue;

            Color c = state.mapPixels[sampleY * state.mapImage.width + sampleX];

            if (ColorMatch(c, COL_PLAYER))
            {
                state.player.pos = (Vector2){ tx * TILE_SIZE, ty * TILE_SIZE - state.player.height };
                foundPlayer = true;
                continue;
            }

            int type = -1;
            if (ColorMatch(c, COL_GROUND)) type = 0;
            else if (ColorMatch(c, COL_WALL)) type = 1;

            if (type >= 0 && state.platformCount < MAX_PLATFORMS)
            {
                state.platforms[state.platformCount].rect = (Rectangle){
                    tx * TILE_SIZE,
                    ty * TILE_SIZE,
                    TILE_SIZE,
                    TILE_SIZE
                };
                state.platforms[state.platformCount].type = type;
                state.platformCount++;
            }
        }
    }

    state.cam.currentScreenX = scrX;
    state.cam.currentScreenY = scrY;

    TraceLog(LOG_INFO, "Screen %d,%d - %d platforms, player: %s, pixel offset: (%d,%d)",
             scrX, scrY, state.platformCount, foundPlayer ? "YES" : "NO",
             pixelStartX, pixelStartY);
}

void InitGame(void)
{
    state.player.speed = 3.0f;
    state.player.gravity = 0.4f;
    state.player.jumpForce = -7.0f;
    state.player.width = 14;
    state.player.height = 14;
    state.player.grounded = false;
    state.player.pos = (Vector2){ 40, 200 };
    state.player.vel = (Vector2){ 0, 0 };

    state.soundOn = true;
    state.volume = 80;

    state.texGround = GenTileTexture(BROWN, DARKBROWN, TILE_SIZE);
    state.texWall   = GenTileTexture(DARKGRAY, GRAY, TILE_SIZE);

    state.target = LoadRenderTexture(GAME_W, GAME_H);
    SetTextureFilter(state.target.texture, TEXTURE_FILTER_POINT);

    if (FileExists("assets/world.png"))
    {
        state.mapImage = LoadImage("assets/world.png");
        state.mapPixels = LoadImageColors(state.mapImage);
        state.mapLoaded = true;

        int totalScreensX = state.mapImage.width / GAME_W;
        int totalScreensY = (state.mapImage.height / GAME_H);
        if (totalScreensY < 1) totalScreensY = 1;

        TraceLog(LOG_INFO, "Map loaded: %dx%d pixels, %dx%d screens",
                 state.mapImage.width, state.mapImage.height,
                 totalScreensX, totalScreensY);

        // Debug: print some pixel colors so you can verify they match
        for (int i = 0; i < 5; i++)
        {
            // Sample across the top
            int sx = i * 100;
            if (sx >= state.mapImage.width) break;
            Color c = state.mapPixels[180 * state.mapImage.width + sx]; // sample middle row
            TraceLog(LOG_INFO, "Pixel [%d,180] = R:%d G:%d B:%d A:%d", sx, c.r, c.g, c.b, c.a);
        }

        LoadScreenPlatforms(0, 0);
    }
    else
    {
        TraceLog(LOG_WARNING, "Map not found! Fallback floor.");
        state.mapLoaded = false;

        for (int x = 0; x < SCREEN_TILES_X; x++)
        {
            state.platforms[state.platformCount].rect = (Rectangle){
                x * TILE_SIZE, (SCREEN_TILES_Y - 1) * TILE_SIZE, TILE_SIZE, TILE_SIZE
            };
            state.platforms[state.platformCount].type = 0;
            state.platformCount++;
        }
        state.player.pos = (Vector2){ 40, (SCREEN_TILES_Y - 2) * TILE_SIZE };
    }

    state.screen = SCREEN_START;
}

void UpdatePlayer(void)
{
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT))       state.player.vel.x = -state.player.speed;
    else if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) state.player.vel.x = state.player.speed;
    else state.player.vel.x = 0;

    if ((IsKeyPressed(KEY_W) || IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_SPACE)) && state.player.grounded)
    {
        state.player.vel.y = state.player.jumpForce;
        state.player.grounded = false;
    }

    state.player.vel.y += state.player.gravity;
    if (state.player.vel.y > 10.0f) state.player.vel.y = 10.0f;

    // Move X
    state.player.pos.x += state.player.vel.x;
    Rectangle pr = { state.player.pos.x, state.player.pos.y, state.player.width, state.player.height };

    for (int i = 0; i < state.platformCount; i++)
    {
        if (CheckCollisionRecs(pr, state.platforms[i].rect) && state.platforms[i].type == 0)
        {
            if (state.player.vel.x > 0)
                state.player.pos.x = state.platforms[i].rect.x - state.player.width;
            else if (state.player.vel.x < 0)
                state.player.pos.x = state.platforms[i].rect.x + state.platforms[i].rect.width;
            state.player.vel.x = 0;
            pr.x = state.player.pos.x;
        }
    }

    // Move Y
    state.player.pos.y += state.player.vel.y;
    pr = (Rectangle){ state.player.pos.x, state.player.pos.y, state.player.width, state.player.height };

    state.player.grounded = false;
    for (int i = 0; i < state.platformCount; i++)
    {
        if (CheckCollisionRecs(pr, state.platforms[i].rect) && state.platforms[i].type == 0)
        {
            if (state.player.vel.y > 0)
            {
                state.player.pos.y = state.platforms[i].rect.y - state.player.height;
                state.player.grounded = true;
            }
            else if (state.player.vel.y < 0)
            {
                state.player.pos.y = state.platforms[i].rect.y + state.platforms[i].rect.height;
            }
            state.player.vel.y = 0;
            pr.y = state.player.pos.y;
        }
    }

    // Screen transitions
    if (state.mapLoaded)
    {
        int maxScrX = (state.mapImage.width / GAME_W) - 1;
        int maxScrY = (state.mapImage.height / GAME_H) - 1;
        if (maxScrX < 0) maxScrX = 0;
        if (maxScrY < 0) maxScrY = 0;

        if (state.player.pos.x >= GAME_W)
        {
            if (state.cam.currentScreenX < maxScrX)
            {
                state.player.pos.x = 0;
                LoadScreenPlatforms(state.cam.currentScreenX + 1, state.cam.currentScreenY);
            }
            else state.player.pos.x = GAME_W - state.player.width;
        }
        else if (state.player.pos.x < 0)
        {
            if (state.cam.currentScreenX > 0)
            {
                state.player.pos.x = GAME_W - state.player.width;
                LoadScreenPlatforms(state.cam.currentScreenX - 1, state.cam.currentScreenY);
            }
            else state.player.pos.x = 0;
        }

        if (state.player.pos.y >= GAME_H)
        {
            if (state.cam.currentScreenY < maxScrY)
            {
                state.player.pos.y = 0;
                LoadScreenPlatforms(state.cam.currentScreenX, state.cam.currentScreenY + 1);
            }
            else state.screen = SCREEN_GAMEOVER;
        }
        else if (state.player.pos.y < 0)
        {
            if (state.cam.currentScreenY > 0)
            {
                state.player.pos.y = GAME_H - state.player.height;
                LoadScreenPlatforms(state.cam.currentScreenX, state.cam.currentScreenY - 1);
            }
            else state.player.pos.y = 0;
        }
    }
    else
    {
        if (state.player.pos.x < 0) state.player.pos.x = 0;
        if (state.player.pos.x > GAME_W - state.player.width)
            state.player.pos.x = GAME_W - state.player.width;
        if (state.player.pos.y > GAME_H)
        {
            state.player.pos.y = (SCREEN_TILES_Y - 2) * TILE_SIZE;
            state.player.vel.y = 0;
        }
    }
}

void DrawCenteredText(const char* text, int y, int fontSize, Color color)
{
    int w = MeasureText(text, fontSize);
    DrawText(text, GAME_W / 2 - w / 2, y, fontSize, color);
}

void UpdateDrawFrame(void)
{
    int winW = GetScreenWidth();
    int winH = GetScreenHeight();

    if (IsKeyPressed(KEY_F)) ToggleFullscreen();

    // --- UPDATE ---
    switch (state.screen)
    {
        case SCREEN_START:
            if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER))
                state.screen = SCREEN_GAME;
            if (IsKeyPressed(KEY_S))
            {
                state.prevScreen = SCREEN_START;
                state.screen = SCREEN_SETTINGS;
            }
            break;

        case SCREEN_GAME:
            if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_P))
                state.screen = SCREEN_PAUSE;
            UpdatePlayer();
            break;

        case SCREEN_PAUSE:
            if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_P))
                state.screen = SCREEN_GAME;
            if (IsKeyPressed(KEY_Q))
                state.screen = SCREEN_START;
            if (IsKeyPressed(KEY_S))
            {
                state.prevScreen = SCREEN_PAUSE;
                state.screen = SCREEN_SETTINGS;
            }
            break;

        case SCREEN_SETTINGS:
            if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE))
                state.screen = state.prevScreen;
            if (IsKeyPressed(KEY_M)) state.soundOn = !state.soundOn;
            if (IsKeyPressed(KEY_UP) && state.volume < 100) state.volume += 10;
            if (IsKeyPressed(KEY_DOWN) && state.volume > 0) state.volume -= 10;
            break;

        case SCREEN_GAMEOVER:
            if (IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER))
            {
                LoadScreenPlatforms(0, 0);
                state.player.vel = (Vector2){ 0, 0 };
                state.screen = SCREEN_GAME;
            }
            if (IsKeyPressed(KEY_Q)) state.screen = SCREEN_START;
            break;
    }

    // --- DRAW TO VIRTUAL SCREEN (640x360) ---
    BeginTextureMode(state.target);

    switch (state.screen)
    {
        case SCREEN_START:
            ClearBackground(BLACK);
            DrawCenteredText("STRANGE PLACES", GAME_H / 2 - 40, 30, WHITE);
            DrawCenteredText("Press SPACE to start", GAME_H / 2 + 10, 16, GRAY);
            DrawCenteredText("S - Settings  |  F - Fullscreen", GAME_H / 2 + 40, 12, DARKGRAY);
            break;

        case SCREEN_GAME:
            ClearBackground((Color){ 30, 30, 40, 255 });

            for (int i = 0; i < state.platformCount; i++)
            {
                Texture2D tex = (state.platforms[i].type == 0) ? state.texGround : state.texWall;
                DrawTextureRec(tex, (Rectangle){ 0, 0, TILE_SIZE, TILE_SIZE },
                    (Vector2){ state.platforms[i].rect.x, state.platforms[i].rect.y }, WHITE);
            }

            // Player
            DrawRectangle(state.player.pos.x, state.player.pos.y,
                          state.player.width, state.player.height, LIME);

            // Debug HUD
            DrawText(TextFormat("Scr:%d,%d  Plat:%d  Pos:%.0f,%.0f  %s",
                     state.cam.currentScreenX, state.cam.currentScreenY,
                     state.platformCount,
                     state.player.pos.x, state.player.pos.y,
                     state.player.grounded ? "GND" : "AIR"),
                     4, 4, 8, WHITE);
            break;

        case SCREEN_PAUSE:
            ClearBackground((Color){ 0, 0, 0, 200 });
            DrawCenteredText("PAUSED", GAME_H / 2 - 30, 28, WHITE);
            DrawCenteredText("P/ESC - Resume", GAME_H / 2 + 10, 14, GRAY);
            DrawCenteredText("S - Settings  |  Q - Quit to Menu", GAME_H / 2 + 30, 12, DARKGRAY);
            break;

        case SCREEN_SETTINGS:
            ClearBackground((Color){ 20, 20, 30, 255 });
            DrawCenteredText("SETTINGS", GAME_H / 2 - 50, 24, WHITE);
            DrawCenteredText(TextFormat("Sound: %s  (M to toggle)", state.soundOn ? "ON" : "OFF"),
                             GAME_H / 2 - 10, 14, state.soundOn ? GREEN : RED);
            DrawCenteredText(TextFormat("Volume: %d%%  (UP/DOWN)", state.volume),
                             GAME_H / 2 + 14, 14, GRAY);
            DrawCenteredText("ESC/BACKSPACE - Back", GAME_H / 2 + 50, 12, DARKGRAY);
            break;

        case SCREEN_GAMEOVER:
            ClearBackground(BLACK);
            DrawCenteredText("GAME OVER", GAME_H / 2 - 20, 28, RED);
            DrawCenteredText("SPACE - Retry  |  Q - Menu", GAME_H / 2 + 20, 14, GRAY);
            break;
    }

    EndTextureMode();

    // --- SCALE TO WINDOW WITH LETTERBOXING ---
    BeginDrawing();
    ClearBackground(BLACK);

    float scaleX = (float)winW / (float)GAME_W;
    float scaleY = (float)winH / (float)GAME_H;
    float scale = (scaleX < scaleY) ? scaleX : scaleY;

    Rectangle src = { 0, 0, (float)GAME_W, -(float)GAME_H }; // negative Y flips render texture
    Rectangle dst = {
        (winW - GAME_W * scale) / 2.0f,
        (winH - GAME_H * scale) / 2.0f,
        GAME_W * scale,
        GAME_H * scale
    };
    DrawTexturePro(state.target.texture, src, dst, (Vector2){ 0, 0 }, 0, WHITE);

    EndDrawing();
}

int main(void)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(GAME_W * 2, GAME_H * 2, "strange places");

    InitGame();

#ifdef PLATFORM_WEB
    emscripten_set_main_loop(UpdateDrawFrame, 0, 1);
#else
    SetTargetFPS(60);
    while (!WindowShouldClose()) UpdateDrawFrame();
#endif

    if (state.mapLoaded)
    {
        UnloadImageColors(state.mapPixels);
        UnloadImage(state.mapImage);
    }
    UnloadTexture(state.texGround);
    UnloadTexture(state.texWall);
    UnloadRenderTexture(state.target);

    CloseWindow();
    return 0;
}
