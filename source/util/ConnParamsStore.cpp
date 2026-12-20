#include "util/ConnParamsStore.h"
#include "util/ILog.h"

#include "FS.h"
#include <cstring>

extern fs::FS &persistentFS;

namespace
{
std::string trim(const std::string &value)
{
    size_t begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return "";
    size_t end = value.find_last_not_of(" \t\r\n");
    return value.substr(begin, end - begin + 1);
}

// values are stored on a single line: strip anything that would break the format
std::string sanitize(const std::string &value)
{
    std::string out;
    out.reserve(value.size());
    for (char c : value) {
        if (c != '\r' && c != '\n')
            out.push_back(c);
    }
    return out;
}
} // namespace

bool ConnParamsStore::isSecretKey(const char *key)
{
    if (!key)
        return false;
    // ParamSpec::secret covers wifi.psk; the passkey is an integer spec but
    // still pairing material, so it is listed explicitly.
    return std::strcmp(key, "wifi.psk") == 0 || std::strcmp(key, "bt.passkey") == 0;
}

bool ConnParamsStore::readAll(std::string &content, fs::FS &fs)
{
    File f = fs.open(PATH, FILE_READ);
    if (!f)
        return false;

    content.clear();
    char buf[128];
    while (f.available()) {
        size_t len = f.readBytes(buf, sizeof(buf));
        if (len == 0)
            break;
        content.append(buf, len);
    }
    f.close();
    return true;
}

bool ConnParamsStore::writeAll(const std::string &content, fs::FS &fs)
{
    File f = fs.open(PATH, FILE_WRITE);
    if (!f) {
        ILOG_WARN("conn_params: cannot open %s for writing", PATH);
        return false;
    }
    size_t written = f.write(reinterpret_cast<const uint8_t *>(content.data()), content.size());
    f.close();
    return written == content.size();
}

std::vector<ConnParamsStore::Section> ConnParamsStore::parse(const std::string &content)
{
    std::vector<Section> sections;
    size_t pos = 0;

    while (pos <= content.size()) {
        size_t eol = content.find('\n', pos);
        std::string line = (eol == std::string::npos) ? content.substr(pos) : content.substr(pos, eol - pos);
        pos = (eol == std::string::npos) ? content.size() + 1 : eol + 1;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';')
            continue;

        if (trimmed.front() == '[' && trimmed.back() == ']') {
            Section section;
            section.name = trim(trimmed.substr(1, trimmed.size() - 2));
            sections.push_back(section);
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos || sections.empty())
            continue;

        sections.back().entries.emplace_back(trim(line.substr(0, eq)), line.substr(eq + 1));
    }
    return sections;
}

std::string ConnParamsStore::format(const std::vector<Section> &sections)
{
    std::string out;
    for (const Section &section : sections) {
        out.push_back('[');
        out.append(section.name);
        out.append("]\n");
        for (const auto &entry : section.entries) {
            out.append(entry.first);
            out.push_back('=');
            out.append(sanitize(entry.second));
            out.push_back('\n');
        }
    }
    return out;
}

NVL ConnParamsStore::load(const std::string &kind)
{
    return load(kind, persistentFS);
}

NVL ConnParamsStore::load(const std::string &kind, fs::FS &fs)
{
    std::string content;
    if (!readAll(content, fs))
        return {};

    for (const Section &section : parse(content)) {
        if (section.name == kind)
            return section.entries;
    }
    return {};
}

bool ConnParamsStore::save(const std::string &kind, const NVL &values, const std::vector<ParamSpec> &specs, bool remember)
{
    return save(kind, values, specs, remember, persistentFS);
}

bool ConnParamsStore::save(const std::string &kind, const NVL &values, const std::vector<ParamSpec> &specs, bool remember,
                           fs::FS &fs)
{
    std::vector<Section> sections;
    std::string content;
    if (readAll(content, fs))
        sections = parse(content);

    Section section;
    section.name = kind;
    for (const auto &value : values) {
        bool secret = isSecretKey(value.first.c_str());
        if (!secret) {
            for (const ParamSpec &spec : specs) {
                if (spec.key && std::strcmp(spec.key, value.first.c_str()) == 0 && spec.type == ParamType::secret)
                    secret = true;
            }
        }
        if (secret && !remember)
            continue;
        if (value.second.empty())
            continue;
        section.entries.emplace_back(value.first, value.second);
    }

    bool replaced = false;
    for (Section &existing : sections) {
        if (existing.name == kind) {
            existing = section;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        sections.push_back(section);

    return writeAll(format(sections), fs);
}

void ConnParamsStore::erase(const std::string &kind)
{
    std::string content;
    if (!readAll(content, persistentFS))
        return;

    std::vector<Section> sections;
    for (const Section &section : parse(content)) {
        if (section.name != kind)
            sections.push_back(section);
    }
    writeAll(format(sections), persistentFS);
}
