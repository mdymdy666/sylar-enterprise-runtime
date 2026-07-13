#include "config.h"
#include "log.h"
#include "env.h"
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <sstream>
#include <memory>
namespace sylar
{
    ConfigVarBase::ptr Config::LookupBase(std::string &name)
    {

        RWMutexType::ReadLock rlock(GetMutex());
        auto ptr = GetDatas().find(name);
        if (ptr == GetDatas().end())
        {
            return nullptr;
        }
        return ptr->second;
    }
    // 完善后的 ListAllMember（含 root 空/Null 检查）

    static bool ListAllMember(const std::string &prefix,
                              const YAML::Node &node,
                              std::list<std::pair<std::string, const YAML::Node>> &output)
    {
        if (prefix.find_first_not_of("abcdefghijklmnopqrstuvwxyz._0123456789[]") != std::string::npos)
        {
            std::cerr << "Config invalid name: " << prefix << " : " << node << std::endl;
            return false;
        }
        output.push_back(std::make_pair(prefix, node));
        if (node.IsMap())
        {
            for (auto it = node.begin();
                 it != node.end(); ++it)
            {
                // 检查key是否为标量类型，避免Scalar()返回空
                if (!it->first.IsScalar())
                {
                    std::cerr << "Config key is not scalar type: " << it->first << std::endl;
                    return false;
                }
                std::string key = it->first.Scalar();
                std::string new_prefix = prefix.empty() ? key : prefix + "." + key;
                if (!ListAllMember(new_prefix, it->second, output))
                {
                    return false;
                }
            }
        }
        else if (node.IsSequence())
        {
            for (size_t i = 0; i < node.size(); ++i)
            {
                // 数组路径格式：prefix[index]（如 config.list[0]）
                std::string new_prefix = prefix.empty()
                                             ? "[" + std::to_string(i) + "]"
                                             : prefix + "[" + std::to_string(i) + "]";
                // 递归遍历数组元素
                if (!ListAllMember(new_prefix, node[i], output))
                {
                    return false;
                }
            }
        }
        return true;
    }

    // 配套的 LoadFromYaml（加根节点检查）
    void Config::LoadFromYaml(const YAML::Node &root)
    {
        std::list<std::pair<std::string, const YAML::Node>> all_nodes;
        ListAllMember("", root, all_nodes);

        for (auto &i : all_nodes)
        {
            std::string key = i.first;
            if (key.empty())
            {
                continue;
            }

            std::transform(key.begin(), key.end(), key.begin(), ::tolower);
            ConfigVarBase::ptr var = LookupBase(key);

            if (var)
            {
                if (i.second.IsScalar())
                {
                    var->fromString(i.second.Scalar());
                }
                else
                {
                    std::stringstream ss;
                    ss << i.second;
                    var->fromString(ss.str());
                }
            }
        }
        std::cout << "LoadYaml OK \n";
    }

    static std::map<std::string, uint64_t> s_file2modifytime;
    static sylar::Mutex s_mutex;

    void Config::LoadFromConfDir(const std::string &path, bool force)
    {
        std::string absoulte_path = sylar::EnvMgr::GetInstance()->getAbsolutePath(path);
        std::vector<std::string> files;
        FSUtil::ListAllFile(files, absoulte_path, ".yml");

        for (auto &i : files)
        {
            {
                struct stat st;
                lstat(i.c_str(), &st);
                sylar::Mutex::Lock lock(s_mutex);
                if (!force && s_file2modifytime[i] == (uint64_t)st.st_mtime)
                {
                    continue;
                }
                s_file2modifytime[i] = st.st_mtime;
            }
            try
            {
                YAML::Node root = YAML::LoadFile(i);
                LoadFromYaml(root);
                std::cout << "LoadConfFile file="
                                         << i << " ok";
            }
            catch (...)
            {
                std::cout << "LoadConfFile file="
                                          << i << " failed";
            }
        }
    }
    void Config::Visit(std::function<void(ConfigVarBase::ptr)> cb)
    {
        RWMutexType::ReadLock rlock(GetMutex());
        ConfigVarMap &m = GetDatas();
        for (auto it = m.begin(); it != m.end(); ++it)
        {
            cb(it->second);
        }
    }

} // namespace sylar