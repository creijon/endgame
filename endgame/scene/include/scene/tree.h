// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#pragma once

#include "node.h"

#include "io/io.h"

#include <vector>

namespace eg::scene {

class Tree
{
    public:
        Tree() = default;
        Tree(const Tree &) = delete;
        Tree(Tree &&) = delete;
        Tree &operator=(const Tree &) = delete;
        Tree &operator=(Tree &&) = delete;

    private:
        std::vector<Node> m_staticNodes;
        std::vector<Node> m_dynamicNodes;
        std::vector<Node> m_prefabNodes;
};

} // namespace eg::scene
