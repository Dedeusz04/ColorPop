#include <opencv2/opencv.hpp>
#include <iostream>
#include <chrono>
#include <thread>
#include <iomanip>
#include <sstream>
#include <opencv2/highgui/highgui_c.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#pragma comment(lib, "Comdlg32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#endif

class IImageProcessor {
public:
    virtual void process(const unsigned char* input, unsigned char* output,
        int width, int height, int channels,
        const int color[3], int tolerance, int brightnessOffset, int numThreads) = 0;
    virtual std::string getName() const = 0;
    virtual ~IImageProcessor() = default;
};

class DllAsmProcessor : public IImageProcessor {
private:
    typedef void (*ProcessImageFunc)(const unsigned char*, unsigned char*, int, int, int,
        const int*, int, int);
    HMODULE hLib = nullptr;
    ProcessImageFunc processFunc = nullptr;

public:
    explicit DllAsmProcessor(const std::wstring& dllName) {
        hLib = LoadLibrary(dllName.c_str());
        if (!hLib) throw std::runtime_error("Nie zaladowano DLL ASM!");
        processFunc = (ProcessImageFunc)GetProcAddress(hLib, "processImage");
        if (!processFunc) {
            FreeLibrary(hLib);
            throw std::runtime_error("Nie znaleziono funkcji processImage w DLL ASM!");
        }
    }

    ~DllAsmProcessor() override { if (hLib) FreeLibrary(hLib); }

    void process(const unsigned char* input, unsigned char* output,
        int width, int height, int channels,
        const int color[3], int tolerance, int brightnessOffset, int numThreads) override {

        if (numThreads <= 1) {
            processFunc(input, output, width, height, channels, color, tolerance, brightnessOffset);
            return;
        }

        std::vector<std::thread> threads;
        int rowsPerThread = height / numThreads;
        int remainder = height % numThreads;
        int startRow = 0;

        for (int t = 0; t < numThreads; ++t) {
            int endRow = startRow + rowsPerThread + (t < remainder ? 1 : 0);
            int rowHeight = endRow - startRow;
            int bytesPerRow = width * channels;

            const unsigned char* inputStart = input + (startRow * bytesPerRow);
            unsigned char* outputStart = output + (startRow * bytesPerRow);

            threads.emplace_back([=]() {
                processFunc(inputStart, outputStart, width, rowHeight, channels,
                    color, tolerance, brightnessOffset);
                });

            startRow = endRow;
        }

        for (auto& thread : threads) thread.join();
    }

    std::string getName() const override { return "ASM x64 (RGBA)"; }
};

class DllCppProcessor : public IImageProcessor {
private:
    typedef void (*ProcessImageFunc)(const unsigned char*, unsigned char*, int, int, int,
        const int*, int, int, int);
    HMODULE hLib = nullptr;
    ProcessImageFunc processFunc = nullptr;

public:
    explicit DllCppProcessor(const std::wstring& dllName) {
        hLib = LoadLibrary(dllName.c_str());
        if (!hLib) throw std::runtime_error("Nie zaladowano DLL C++!");
        processFunc = (ProcessImageFunc)GetProcAddress(hLib, "processImage");
        if (!processFunc) {
            FreeLibrary(hLib);
            throw std::runtime_error("Nie znaleziono funkcji processImage w DLL C++!");
        }
    }

    ~DllCppProcessor() override { if (hLib) FreeLibrary(hLib); }

    void process(const unsigned char* input, unsigned char* output,
        int width, int height, int channels,
        const int color[3], int tolerance, int brightnessOffset, int numThreads) override {
        processFunc(input, output, width, height, channels, color, tolerance, brightnessOffset, numThreads);
    }

    std::string getName() const override { return "C++ (RGBA)"; }
};

class ColorPopApp {
private:
    std::unique_ptr<IImageProcessor> processorAsm, processorCpp;
    IImageProcessor* currentProcessor = nullptr;

    cv::Mat imgOriginal, imgProcessed, displayImage;
    cv::Mat imgFullSize, imgFullProcessed;
    int selectedColor[3] = { 255, 0, 0 };
    int tolerance = 50, brightnessOffset = 0, numThreads = 1;
    double lastProcessingTime = 0.0;
    bool running = true, imageLoaded = false, processed = false, useAsmDll = true;

    static const int TRACKBAR_HEIGHT = 120;
    static const int CONTROL_PANEL_HEIGHT = 300;  // Zwiększono dla pól RGB
    static const int INFO_PANEL_HEIGHT = 70;
    static const int TOTAL_HEIGHT = 900;
    static const int WINDOW_WIDTH = 1000;
    static const int DISPLAY_HEIGHT = TOTAL_HEIGHT - TRACKBAR_HEIGHT;

    int imageDisplayX = 0, imageDisplayY = 0;

    std::string inputR = "255", inputG = "0", inputB = "0";
    enum class ActiveInput { NONE, R, G, B } activeInput = ActiveInput::NONE;

    struct Button {
        cv::Rect rect;
        std::string label;
        cv::Scalar color, hoverColor;
        bool isHovered = false;

        Button(int x = 0, int y = 0, int w = 0, int h = 0, std::string lbl = "", cv::Scalar col = cv::Scalar(70, 130, 180))
            : rect(x, y, w, h), label(lbl), color(col), hoverColor(col[0] * 1.2, col[1] * 1.2, col[2] * 1.2) {
        }

        bool contains(int x, int y) { return rect.contains(cv::Point(x, y)); }
    } btnLoadImage, btnStart, btnSaveImage, btnToggleDll;

    struct InputField {
        cv::Rect rect;
        bool isActive = false;
        bool contains(int x, int y) { return rect.contains(cv::Point(x, y)); }
    } inputFieldR, inputFieldG, inputFieldB;

    static void onMouse(int event, int x, int y, int, void* userdata) {
        ColorPopApp* app = static_cast<ColorPopApp*>(userdata);

        if (event == cv::EVENT_LBUTTONDOWN) {
            if (app->btnLoadImage.contains(x, y)) { app->loadImageDialog(); return; }
            if (app->imageLoaded && app->btnStart.contains(x, y)) { app->processImage(); return; }
            if (app->processed && app->btnSaveImage.contains(x, y)) { app->saveImageDialog(); return; }
            if (app->imageLoaded && app->btnToggleDll.contains(x, y)) { app->toggleDll(); return; }

            
            app->activeInput = ActiveInput::NONE;
            if (app->imageLoaded && app->inputFieldR.contains(x, y)) { app->activeInput = ActiveInput::R; return; }
            if (app->imageLoaded && app->inputFieldG.contains(x, y)) { app->activeInput = ActiveInput::G; return; }
            if (app->imageLoaded && app->inputFieldB.contains(x, y)) { app->activeInput = ActiveInput::B; return; }

            if (app->imageLoaded) {
                int imageY = y - app->imageDisplayY;
                int imageX = x - app->imageDisplayX;
                if (imageY >= 0 && imageY < app->imgOriginal.rows && imageX >= 0 && imageX < app->imgOriginal.cols) {
                    cv::Vec3b pixel = app->imgOriginal.at<cv::Vec3b>(imageY, imageX);
                    app->selectedColor[0] = pixel[0];
                    app->selectedColor[1] = pixel[1];
                    app->selectedColor[2] = pixel[2];

                    
                    app->inputB = std::to_string((int)pixel[0]);
                    app->inputG = std::to_string((int)pixel[1]);
                    app->inputR = std::to_string((int)pixel[2]);

                    app->processed = false;
                }
            }
        }

        if (event == cv::EVENT_MOUSEMOVE) {
            app->btnLoadImage.isHovered = app->btnLoadImage.contains(x, y);
            app->btnStart.isHovered = app->btnStart.contains(x, y) && app->imageLoaded;
            app->btnSaveImage.isHovered = app->btnSaveImage.contains(x, y) && app->processed;
            app->btnToggleDll.isHovered = app->btnToggleDll.contains(x, y) && app->imageLoaded;
        }
    }

    static void onToleranceChange(int value, void* userdata) {
        static_cast<ColorPopApp*>(userdata)->tolerance = value;
        static_cast<ColorPopApp*>(userdata)->processed = false;
    }

    static void onThreadsChange(int value, void* userdata) {
        if (value < 1) value = 1;
        static_cast<ColorPopApp*>(userdata)->numThreads = value;
        static_cast<ColorPopApp*>(userdata)->processed = false;
    }

    static void onBrightnessChange(int value, void* userdata) {
        static_cast<ColorPopApp*>(userdata)->brightnessOffset = value - 100;
        static_cast<ColorPopApp*>(userdata)->processed = false;
    }

    void drawTextWithShadow(const std::string& text, cv::Point pos, double scale,
        cv::Scalar color, int thickness) {
        cv::putText(displayImage, text, cv::Point(pos.x + 2, pos.y + 2),
            cv::FONT_HERSHEY_DUPLEX, scale, cv::Scalar(0, 0, 0), thickness);
        cv::putText(displayImage, text, pos, cv::FONT_HERSHEY_DUPLEX, scale, color, thickness);
    }

    
    void handleKeyPress(int key) {
        if (activeInput == ActiveInput::NONE) return;

        std::string* current = nullptr;
        if (activeInput == ActiveInput::R) current = &inputR;
        else if (activeInput == ActiveInput::G) current = &inputG;
        else if (activeInput == ActiveInput::B) current = &inputB;

        if (!current) return;

        if (key >= '0' && key <= '9') {
            if (current->length() < 3) *current += (char)key;
            processed = false;
        }
        else if (key == 8 && !current->empty()) { 
            current->pop_back();
            processed = false;
        }
        else if (key == 13) { 
            applyRGBValues();
        }
        else if (key == 9) { 
            if (activeInput == ActiveInput::R) activeInput = ActiveInput::G;
            else if (activeInput == ActiveInput::G) activeInput = ActiveInput::B;
            else if (activeInput == ActiveInput::B) activeInput = ActiveInput::R;
        }
    }

    void applyRGBValues() {
        try {
            int r = std::min(255, std::max(0, std::stoi(inputR.empty() ? "0" : inputR)));
            int g = std::min(255, std::max(0, std::stoi(inputG.empty() ? "0" : inputG)));
            int b = std::min(255, std::max(0, std::stoi(inputB.empty() ? "0" : inputB)));

            selectedColor[0] = b;  
            selectedColor[1] = g;
            selectedColor[2] = r;

            inputR = std::to_string(r);
            inputG = std::to_string(g);
            inputB = std::to_string(b);

            processed = false;
            activeInput = ActiveInput::NONE;
        }
        catch (...) {
           
        }
    }

    
    void drawInputField(const InputField& field, const std::string& text, bool isActive) {
        cv::Scalar bgColor = isActive ? cv::Scalar(80, 80, 120) : cv::Scalar(50, 50, 50);
        cv::Scalar borderColor = isActive ? cv::Scalar(0, 150, 255) : cv::Scalar(150, 150, 150);

        cv::rectangle(displayImage, field.rect, bgColor, -1);
        cv::rectangle(displayImage, field.rect, borderColor, 2);

        if (!text.empty()) {
            cv::putText(displayImage, text, cv::Point(field.rect.x + 8, field.rect.y + 20),
                cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(255, 255, 255), 1);
        }

        
        if (isActive) {
            int cursorX = field.rect.x + 10 + text.length() * 10;
            cv::line(displayImage, cv::Point(cursorX, field.rect.y + 8),
                cv::Point(cursorX, field.rect.y + field.rect.height - 8),
                cv::Scalar(255, 255, 255), 2);
        }
    }
    public:
        explicit ColorPopApp(std::unique_ptr<IImageProcessor> procAsm, std::unique_ptr<IImageProcessor> procCpp)
            : processorAsm(std::move(procAsm)), processorCpp(std::move(procCpp)) {
            currentProcessor = processorAsm.get();
            int hwThreads = std::thread::hardware_concurrency();
            numThreads = (hwThreads > 0) ? hwThreads : 4;
        }

        void run(const std::string& imagePath = "") {
            createDefaultDisplay();

            cv::namedWindow("Color Pop - Bartosz Kepa", cv::WINDOW_AUTOSIZE | cv::WINDOW_GUI_NORMAL);
            
           
            HWND hwnd = FindWindowA(NULL, "Color Pop - Bartosz Kepa");
            if (hwnd) {
                LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
                style &= ~WS_MAXIMIZEBOX;  
                SetWindowLongPtr(hwnd, GWL_STYLE, style);
                SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            }
            
            cv::setMouseCallback("Color Pop - Bartosz Kepa", onMouse, this);

            cv::createTrackbar("Tolerancja", "Color Pop - Bartosz Kepa", &tolerance, 255, onToleranceChange, this);
            cv::createTrackbar("Watki", "Color Pop - Bartosz Kepa", &numThreads, 64, onThreadsChange, this);
            cv::setTrackbarMin("Watki", "Color Pop - Bartosz Kepa", 1);

            int brightnessTrackbar = 100;
            cv::createTrackbar("Odcien szarosci", "Color Pop - Bartosz Kepa", &brightnessTrackbar, 200, onBrightnessChange, this);
            cv::setTrackbarPos("Odcien szarosci", "Color Pop - Bartosz Kepa", 100);

            if (!imagePath.empty()) loadImage(imagePath);

            while (running) {
                updateDisplay();
                cv::imshow("Color Pop - Bartosz Kepa", displayImage);

               
                int key = cv::waitKeyEx(30);
                if (key >= 0) handleKeyPress(key);

                if (key == 27 || cv::getWindowProperty("Color Pop - Bartosz Kepa", cv::WND_PROP_VISIBLE) < 1) {
                    running = false;
                }
            }
            cv::destroyAllWindows();
        }

private:
    void toggleDll() {
        useAsmDll = !useAsmDll;
        currentProcessor = useAsmDll ? processorAsm.get() : processorCpp.get();
        processed = false;
    }

    void createDefaultDisplay() {
        displayImage = cv::Mat(DISPLAY_HEIGHT, WINDOW_WIDTH, CV_8UC3, cv::Scalar(45, 45, 48));

        int btnWidth = 240, btnHeight = 55;
        int startX = (WINDOW_WIDTH - btnWidth) / 2;
        int startY = ((DISPLAY_HEIGHT - btnHeight) / 2 + 50)+100;

        btnLoadImage = Button(startX, startY, btnWidth, btnHeight, "Wczytaj obraz", cv::Scalar(0, 120, 215));
    }

    void loadImageDialog() {
#ifdef _WIN32
        OPENFILENAME ofn;
        wchar_t szFile[260] = { 0 };
        ZeroMemory(&ofn, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.lpstrFile = szFile;
        ofn.nMaxFile = sizeof(szFile);
        ofn.lpstrFilter = L"Pliki graficzne\0*.jpg;*.jpeg;*.png;*.bmp\0";
        ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;

        if (GetOpenFileName(&ofn) == TRUE) {
            std::wstring ws(szFile);
            loadImage(std::string(ws.begin(), ws.end()));
        }
#endif
    }

    void loadImage(const std::string& path) {
        cv::Mat temp = cv::imread(path);
        if (temp.empty()) return;

        cv::Mat tempRGBA;
        cv::cvtColor(temp, tempRGBA, cv::COLOR_BGR2BGRA);
        imgFullSize = tempRGBA;
        imgFullProcessed = cv::Mat(imgFullSize.rows, imgFullSize.cols, CV_8UC4);

        const int IMAGE_AREA_HEIGHT = DISPLAY_HEIGHT - CONTROL_PANEL_HEIGHT - INFO_PANEL_HEIGHT;
        double scale = std::min(
            static_cast<double>(WINDOW_WIDTH) / temp.cols,
            static_cast<double>(IMAGE_AREA_HEIGHT) / temp.rows
        );

        if (scale < 1.0) {
            cv::resize(temp, imgOriginal, cv::Size(), scale, scale, cv::INTER_LINEAR);
        }
        else {
            imgOriginal = temp;
        }

        imgProcessed = imgOriginal.clone();
        imageLoaded = true;
        processed = false;
        displayImage = cv::Mat(DISPLAY_HEIGHT, WINDOW_WIDTH, CV_8UC3, cv::Scalar(45, 45, 48));
        updateButtonPositions();
    }

    void updateButtonPositions() {
        if (!imageLoaded) return;

        int panelY = DISPLAY_HEIGHT - CONTROL_PANEL_HEIGHT + 15;
        int btnWidth = 170, btnHeight = 45, btnSpacing = 18;
        int totalWidth = btnWidth * 4 + btnSpacing * 3;
        int startX = (WINDOW_WIDTH - totalWidth) / 2;

        btnLoadImage = Button(startX, panelY, btnWidth, btnHeight, "Wczytaj obraz", cv::Scalar(0, 120, 215));
        btnStart = Button(startX + btnWidth + btnSpacing, panelY, btnWidth, btnHeight, "START", cv::Scalar(16, 124, 16));
        btnSaveImage = Button(startX + (btnWidth + btnSpacing) * 2, panelY, btnWidth, btnHeight, "Zapisz wynik", cv::Scalar(0, 103, 192));
        btnToggleDll = Button(startX + (btnWidth + btnSpacing) * 3, panelY, btnWidth, btnHeight, "Przelacz Dll", cv::Scalar(142, 68, 173));

        int fieldWidth = 60, fieldHeight = 35;
        int fieldX = 620;  
        int fieldY = panelY + 195;
        int fieldSpacing = 70;

        inputFieldR.rect = cv::Rect(fieldX, fieldY, fieldWidth, fieldHeight);
        inputFieldG.rect = cv::Rect(fieldX + fieldSpacing, fieldY, fieldWidth, fieldHeight);
        inputFieldB.rect = cv::Rect(fieldX + fieldSpacing * 2, fieldY, fieldWidth, fieldHeight);
    }

    void processImage() {
        if (!imageLoaded || !currentProcessor) return;

        auto start = std::chrono::high_resolution_clock::now();

        currentProcessor->process(imgFullSize.data, imgFullProcessed.data,
            imgFullSize.cols, imgFullSize.rows, 4,
            selectedColor, tolerance, brightnessOffset, numThreads);

        auto end = std::chrono::high_resolution_clock::now();
        lastProcessingTime = std::chrono::duration<double, std::milli>(end - start).count();

        cv::Mat fullBGR;
        cv::cvtColor(imgFullProcessed, fullBGR, cv::COLOR_BGRA2BGR);

        if (fullBGR.size() != imgProcessed.size()) {
            cv::resize(fullBGR, imgProcessed, imgProcessed.size(), 0, 0, cv::INTER_LINEAR);
        }
        else {
            imgProcessed = fullBGR.clone();
        }

        processed = true;
    }

    void saveImageDialog() {
        if (!processed) return;

#ifdef _WIN32
        OPENFILENAME ofn;
        wchar_t szFile[260] = L"color_pop_result.png";
        ZeroMemory(&ofn, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.lpstrFile = szFile;
        ofn.nMaxFile = sizeof(szFile);
        ofn.lpstrFilter = L"PNG\0*.png\0JPEG\0*.jpg\0";
        ofn.lpstrDefExt = L"png";
        ofn.Flags = OFN_OVERWRITEPROMPT;

        if (GetSaveFileName(&ofn) == TRUE) {
            std::wstring ws(szFile);
            cv::Mat saveBGR;
            cv::cvtColor(imgFullProcessed, saveBGR, cv::COLOR_BGRA2BGR);
            cv::imwrite(std::string(ws.begin(), ws.end()), saveBGR);
        }
#endif
    }

    void updateDisplay() {
        if (!imageLoaded) {
            displayImage.setTo(cv::Scalar(45, 45, 48));
            drawTextWithShadow("COLOR POP", cv::Point(360, 320), 2.2, cv::Scalar(0, 150, 255), 3);
            drawTextWithShadow("Projekt JA - Bartosz Kepa", cv::Point(310, 380), 0.85, cv::Scalar(200, 200, 200), 2);
            drawTextWithShadow("Kliknij przycisk ponizej aby rozpoczac", cv::Point(230, 450), 0.85, cv::Scalar(220, 220, 220), 2);
            drawButton(btnLoadImage, true);
            return;
        }

        displayImage.setTo(cv::Scalar(45, 45, 48));
        drawInfoPanel();

        int availableHeight = DISPLAY_HEIGHT - INFO_PANEL_HEIGHT - CONTROL_PANEL_HEIGHT;
        int xOffset = (WINDOW_WIDTH - imgOriginal.cols) / 2;
        int yOffset = INFO_PANEL_HEIGHT + (availableHeight - imgOriginal.rows) / 2;

        imageDisplayX = xOffset;
        imageDisplayY = yOffset;

        if (xOffset >= 0 && yOffset >= 0) {
            cv::Rect imageROI(xOffset, yOffset, imgOriginal.cols, imgOriginal.rows);
            (processed ? imgProcessed : imgOriginal).copyTo(displayImage(imageROI));
        }

        drawControlPanel();
    }

    void drawInfoPanel() {
        cv::rectangle(displayImage, cv::Rect(0, 0, WINDOW_WIDTH, INFO_PANEL_HEIGHT), cv::Scalar(30, 30, 30), -1);
        cv::line(displayImage, cv::Point(0, INFO_PANEL_HEIGHT - 1), cv::Point(WINDOW_WIDTH, INFO_PANEL_HEIGHT - 1), cv::Scalar(0, 120, 215), 2);

        std::string libName = "Biblioteka: " + currentProcessor->getName();
        drawTextWithShadow(libName, cv::Point(20, 28), 0.7, cv::Scalar(0, 200, 255), 2);

        if (processed) {
            std::ostringstream timeStr;
            timeStr << "Czas: " << std::fixed << std::setprecision(3) << lastProcessingTime << " ms";
            drawTextWithShadow(timeStr.str(), cv::Point(20, 55), 0.7, cv::Scalar(100, 255, 100), 2);
        }

        drawTextWithShadow("Watki: " + std::to_string(numThreads), cv::Point(820, 28), 0.7, cv::Scalar(255, 255, 255), 2);
        drawTextWithShadow(std::to_string(imgFullSize.cols) + " x " + std::to_string(imgFullSize.rows) + " px",
            cv::Point(780, 55), 0.65, cv::Scalar(255, 255, 255), 2);
    }

    void drawControlPanel() {
        int panelY = DISPLAY_HEIGHT - CONTROL_PANEL_HEIGHT;
        cv::rectangle(displayImage, cv::Rect(0, panelY, WINDOW_WIDTH, CONTROL_PANEL_HEIGHT), cv::Scalar(30, 30, 30), -1);
        cv::line(displayImage, cv::Point(0, panelY), cv::Point(WINDOW_WIDTH, panelY), cv::Scalar(0, 120, 215), 2);

        drawButton(btnLoadImage, true);
        drawButton(btnStart, imageLoaded);
        drawButton(btnSaveImage, processed);
        drawButton(btnToggleDll, imageLoaded);

        int colorBoxSize = 75, colorBoxX = 30, colorBoxY = panelY + 105;
        cv::rectangle(displayImage, cv::Rect(colorBoxX, colorBoxY, colorBoxSize, colorBoxSize),
            cv::Scalar(selectedColor[0], selectedColor[1], selectedColor[2]), -1);
        cv::rectangle(displayImage, cv::Rect(colorBoxX, colorBoxY, colorBoxSize, colorBoxSize), cv::Scalar(255, 255, 255), 3);

        drawTextWithShadow("Wybrany kolor:", cv::Point(colorBoxX - 5, colorBoxY - 15), 0.62, cv::Scalar(200, 200, 200), 2);

        std::ostringstream rgbStr;
        rgbStr << "RGB(" << (int)selectedColor[2] << "," << (int)selectedColor[1] << "," << (int)selectedColor[0] << ")";
        drawTextWithShadow(rgbStr.str(), cv::Point(colorBoxX - 15, colorBoxY + colorBoxSize + 28), 0.52, cv::Scalar(200, 200, 200), 1);

        int instrX = 190, instrY = panelY + 90;
        drawTextWithShadow("INSTRUKCJE:", cv::Point(instrX, instrY), 0.7, cv::Scalar(0, 200, 255), 2);
        drawTextWithShadow("- Kliknij na obraz aby wybrac kolor", cv::Point(instrX, instrY + 35), 0.52, cv::Scalar(220, 220, 220), 1);
        drawTextWithShadow("- Dostosuj parametry suwakami", cv::Point(instrX, instrY + 60), 0.52, cv::Scalar(220, 220, 220), 1);
        drawTextWithShadow("- Nacisnij START aby przetworzyc", cv::Point(instrX, instrY + 85), 0.52, cv::Scalar(220, 220, 220), 1);
        drawTextWithShadow("- ESC lub X aby wyjsc", cv::Point(instrX, instrY + 110), 0.52, cv::Scalar(220, 220, 220), 1);

        int rgbY = instrY + 145;
        drawTextWithShadow("Wpisz RGB (Enter = zatwierdz):", cv::Point(instrX, rgbY), 0.55, cv::Scalar(200, 200, 200), 1);

        drawInputField(inputFieldR, inputR, activeInput == ActiveInput::R);
        drawInputField(inputFieldG, inputG, activeInput == ActiveInput::G);
        drawInputField(inputFieldB, inputB, activeInput == ActiveInput::B);

        drawTextWithShadow("R", cv::Point(inputFieldR.rect.x + 23, inputFieldR.rect.y - 8), 0.6, cv::Scalar(100, 100, 255), 2);
        drawTextWithShadow("G", cv::Point(inputFieldG.rect.x + 23, inputFieldG.rect.y - 8), 0.6, cv::Scalar(100, 255, 100), 2);
        drawTextWithShadow("B", cv::Point(inputFieldB.rect.x + 23, inputFieldB.rect.y - 8), 0.6, cv::Scalar(255, 100, 100), 2);
    }

    void drawButton(const Button& btn, bool enabled) {
        cv::Scalar color = enabled ? (btn.isHovered ? btn.hoverColor : btn.color) : cv::Scalar(80, 80, 80);

        cv::Rect shadow = btn.rect;
        shadow.x += 4; shadow.y += 4;
        cv::rectangle(displayImage, shadow, cv::Scalar(20, 20, 20), -1);
        cv::rectangle(displayImage, btn.rect, color, -1);
        cv::rectangle(displayImage, btn.rect, cv::Scalar(200, 200, 200), 2);

        int baseline;
        cv::Size textSize = cv::getTextSize(btn.label, cv::FONT_HERSHEY_DUPLEX, 0.62, 2, &baseline);
        cv::Point textOrg(btn.rect.x + (btn.rect.width - textSize.width) / 2,
            btn.rect.y + (btn.rect.height + textSize.height) / 2);

        cv::putText(displayImage, btn.label, cv::Point(textOrg.x + 1, textOrg.y + 1),
            cv::FONT_HERSHEY_DUPLEX, 0.62, cv::Scalar(0, 0, 0), 2);
        cv::putText(displayImage, btn.label, textOrg, cv::FONT_HERSHEY_DUPLEX, 0.62, cv::Scalar(255, 255, 255), 2);
    }
};

int main(int argc, char* argv[]) {
#ifdef _WIN32
    FreeConsole();
#endif

    try {
        auto processorAsm = std::make_unique<DllAsmProcessor>(L"ColorPopAsmDLL.dll");
        auto processorCpp = std::make_unique<DllCppProcessor>(L"ColorPopCppDLL.dll");

        ColorPopApp app(std::move(processorAsm), std::move(processorCpp));
        app.run(argc > 1 ? argv[1] : "");
    }
    catch (const std::exception& ex) {
        cv::Mat errorImg(400, 600, CV_8UC3, cv::Scalar(30, 30, 30));
        cv::putText(errorImg, "BLAD KRYTYCZNY!", cv::Point(150, 100), cv::FONT_HERSHEY_DUPLEX, 1.0, cv::Scalar(0, 0, 255), 3);
        cv::putText(errorImg, ex.what(), cv::Point(50, 180), cv::FONT_HERSHEY_DUPLEX, 0.5, cv::Scalar(255, 255, 255), 1);
        cv::imshow("Blad", errorImg);
        cv::waitKey(10000);
        return -1;
    }
    return 0;
}