////////////////////////////////////////////////////////////////////
//                Copyright Oliver J. Rosten 2018.                //
// Distributed under the GNU GENERAL PUBLIC LICENSE, Version 3.0. //
//    (See accompanying file LICENSE.md or copy at                //
//          https://www.gnu.org/licenses/gpl-3.0.en.html)         //
////////////////////////////////////////////////////////////////////

#pragma once

/** \file
    \brief Classes to allow homogeneous treatment of graphs with
           empty/non-empty node weights.

    These classes are designed to be inherited from publicly, in order that
    graphs may aggregate the interface of the node storage. For empty node
    weights, the node storage specialization is itself empty, so that the
    empty base optimization can give it no space in a graph. MSVC does so
    for an empty base that follows another base only where the deriving
    class is declared with SEQUOIA_MSVC_EMPTY_BASE_HACK, as graph_primitive
    is.

 */

#include "sequoia/Algorithms/Algorithms.hpp"
#include "sequoia/Core/ContainerUtilities/Iterator.hpp"
#include "sequoia/Core/Numeric/IntegerConversions.hpp"
#include "sequoia/Maths/Graph/EdgesAndNodesUtilities.hpp"
#include "sequoia/Maths/Graph/GraphErrors.hpp"

#include <algorithm>
#include <functional>
#include <type_traits>
#include <vector>

namespace sequoia::maths
{
  //===================================Storage for the list of nodes===================================//

  template<class T>
  inline constexpr bool has_get_allocator{
    requires(const T& t) { t.get_allocator(); }
  };

  template<class Weight, class Container>
  class node_storage_base
  {
  public:
    using weight_type                = Weight;
    using node_weight_container_type = Container;
    using size_type                  = node_weight_container_type::size_type;

    using iterator           = node_weight_container_type::iterator;
    using reverse_iterator   = node_weight_container_type::reverse_iterator;
    using node_weights_range = std::ranges::subrange<iterator>;

    using const_iterator           = node_weight_container_type::const_iterator;
    using const_reverse_iterator   = node_weight_container_type::const_reverse_iterator;
    using const_node_weights_range = std::ranges::subrange<const_iterator>;

    [[nodiscard]]
    constexpr auto size() const noexcept { return m_NodeWeights.size(); }

    [[nodiscard]]
    constexpr iterator begin_node_weights() noexcept
      requires std::indirectly_writable<iterator, std::iter_value_t<iterator>>
    {
      return m_NodeWeights.begin();
    }

    [[nodiscard]]
    constexpr reverse_iterator rbegin_node_weights() noexcept
      requires std::indirectly_writable<iterator, std::iter_value_t<iterator>>
    {
      return m_NodeWeights.rbegin();
    }

    [[nodiscard]]
    constexpr const_iterator cbegin_node_weights() const noexcept
    {
      return m_NodeWeights.cbegin();
    }

    [[nodiscard]]
    constexpr const_reverse_iterator crbegin_node_weights() const noexcept
    {
      return m_NodeWeights.crbegin();
    }

    [[nodiscard]]
    constexpr iterator end_node_weights() noexcept
      requires std::indirectly_writable<iterator, std::iter_value_t<iterator>>
    {
      return m_NodeWeights.end();
    }

    [[nodiscard]]
    constexpr reverse_iterator rend_node_weights() noexcept
      requires std::indirectly_writable<iterator, std::iter_value_t<iterator>>
    {
      return m_NodeWeights.rend();
    }

    [[nodiscard]]
    constexpr const_iterator cend_node_weights() const noexcept
    {
      return m_NodeWeights.cend();
    }

    [[nodiscard]]
    constexpr const_reverse_iterator crend_node_weights() const noexcept
    {
      return m_NodeWeights.crend();
    }

    [[nodiscard]]
    constexpr node_weights_range node_weights() noexcept
      requires std::indirectly_writable<iterator, std::iter_value_t<iterator>>
    {
      return {begin_node_weights(), end_node_weights()};
    }

    [[nodiscard]]
    constexpr const_node_weights_range node_weights() const noexcept
    {
      return {cbegin_node_weights(), cend_node_weights()};
    }

    [[nodiscard]]
    constexpr const_node_weights_range cnode_weights() const noexcept
    {
      return node_weights();
    }

    /** \brief Sets the node weight at `pos` to `w`.

        Gives the strong exception guarantee in the case below.

        \throws std::out_of_range if `pos` is `cend_node_weights()`.
     */
    template<class W>
    constexpr void set_node_weight(const_iterator pos, W w)
    {
      const auto index{index_of(pos)};
      graph_errors::check_node_index_range(size(), index);

      m_NodeWeights[index] = std::move(w);
    }

    /** \brief Applies `fn` to the node weight at `pos`, and returns the result.

        Gives the strong exception guarantee in the case below.

        \throws std::out_of_range if `pos` is `cend_node_weights()`.
     */
    template<class Fn>
      requires std::invocable<Fn&, weight_type&>
    constexpr std::invoke_result_t<Fn&, weight_type&> mutate_node_weight(const_iterator pos, Fn fn)
    {
      const auto index{index_of(pos)};
      graph_errors::check_node_index_range(size(), index);

      return std::invoke(fn, m_NodeWeights[index]);
    }

    [[nodiscard]]
    friend constexpr bool operator==(const node_storage_base&, const node_storage_base&) noexcept
      requires deep_equality_comparable<weight_type>
        = default;
  protected:
    constexpr node_storage_base() = default;

    constexpr explicit node_storage_base(const size_type n)
      : m_NodeWeights(n)
    {}

    template<std::size_t N>
    constexpr node_storage_base(const std::array<weight_type, N>& weights)
      : m_NodeWeights(weights)
    {}

    constexpr node_storage_base(std::initializer_list<weight_type> weights)
      : m_NodeWeights(weights)
    {}

    template<alloc Allocator>
    constexpr explicit node_storage_base(const Allocator& allocator)
      : m_NodeWeights(allocator)
    {}

    template<alloc Allocator>
    constexpr node_storage_base(const size_t n, const Allocator& allocator)
      : m_NodeWeights(n, allocator)
    {}

    template<alloc Allocator>
    constexpr node_storage_base(std::initializer_list<weight_type> weights, const Allocator& allocator)
      : m_NodeWeights(weights, allocator)
    {}

    constexpr node_storage_base(const node_storage_base&)
      requires is_deep_copy_constructible_v<node_weight_container_type> = default;

    template<alloc Allocator>
      requires is_deep_copy_constructible_v<node_weight_container_type>
    constexpr node_storage_base(const node_storage_base& other, const Allocator& allocator)
      : m_NodeWeights(other.m_NodeWeights, allocator)
    {}

    constexpr node_storage_base(node_storage_base&&) noexcept = default;

    template<alloc Allocator>
    constexpr node_storage_base(node_storage_base&& s, const Allocator& allocator) noexcept
      : m_NodeWeights(std::move(s.m_NodeWeights), allocator)
    {}

    ~node_storage_base() = default;

    constexpr node_storage_base& operator=(const node_storage_base&)
      requires is_deep_copy_assignable_v<node_weight_container_type> = default;
    constexpr node_storage_base& operator=(node_storage_base&&) noexcept = default;

    constexpr void swap(node_storage_base& rhs)
      noexcept(noexcept(std::ranges::swap(this->m_NodeWeights, rhs.m_NodeWeights)))
    {
      std::ranges::swap(m_NodeWeights, rhs.m_NodeWeights);
    }

    /** \brief Swaps the weights of nodes `i` and `j`.

        Gives the strong exception guarantee in the case below.

        \throws std::out_of_range if `i`, `j` or both are not less than
        `size()`.
     */
    // TODO: consider throwing semantics
    constexpr void swap_nodes(const size_type i, const size_type j)
    {
      graph_errors::check_node_index_range(size(), i, j);

      std::ranges::swap(m_NodeWeights[i], m_NodeWeights[j]);
    }

    /** \brief Moves the weight of each node `i` to position
               `destinations[i]`.

        Does not copy `destinations`.

        \throws std::invalid_argument if `destinations` is not a permutation
        of the nodes' indices. The weights are then in an unspecified order.
     */
    template<integer Index, alloc IndexAllocator>
    constexpr void permute_nodes(std::vector<Index, IndexAllocator>&& destinations)
    {
      sequoia::permute(m_NodeWeights, std::move(destinations));
    }

    auto get_node_allocator() const
      requires has_get_allocator<node_weight_container_type>
    {
      return m_NodeWeights.get_allocator();
    }

    void reserve(const size_type newCapacity)
    {
      m_NodeWeights.reserve(newCapacity);
    }

    size_type capacity() const noexcept
    {
      return m_NodeWeights.capacity();
    }

    void shrink_to_fit()
    {
      m_NodeWeights.shrink_to_fit();
    }

    template<class... Args>
    void add_node(Args&&... args)
    {
      m_NodeWeights.emplace_back(std::forward<Args>(args)...);
    }

    template<class... Args>
    constexpr const_iterator insert_node(const_iterator pos, Args&&... args)
    {
      auto iter = m_NodeWeights.emplace(pos, std::forward<Args>(args)...);

      return cbegin_node_weights() + std::ranges::distance(m_NodeWeights.begin(), iter);
    }

    /** \brief Erases the node weight at `pos`.

        Gives the strong exception guarantee in the case below.

        \throws std::out_of_range if `pos` is `cend_node_weights()`.
     */
    constexpr const_iterator erase_node(const_iterator pos)
    {
      graph_errors::check_node_index_range(size(), index_of(pos));

      return const_iterator{m_NodeWeights.erase(pos)};
    }

    /** \brief Erases the node weights from `first` up to, but not
               including, `last`.

        Gives the strong exception guarantee in the case below.

        \throws std::out_of_range if `first` is beyond `last`.
     */
    const_iterator erase_nodes(const_iterator first, const_iterator last)
    {
      graph_errors::check_node_range_not_reversed(index_of(first), index_of(last));

      return const_iterator{m_NodeWeights.erase(first, last)};
    }

    void clear() noexcept
    {
      m_NodeWeights.clear();
    }

  private:
    node_weight_container_type m_NodeWeights{};

    [[nodiscard]]
    constexpr size_type index_of(const_iterator pos) const
    {
      return numeric::unchecked_conversion_to<size_type>(std::ranges::distance(cbegin_node_weights(), pos));
    }
  };

  template<class Weight, class Container = std::vector<Weight>>
  class node_storage : public node_storage_base<Weight, Container>
  {
    using base_type = node_storage_base<Weight, Container>;
  public:
    using size_type   = base_type::size_type;
    using weight_type = base_type::weight_type;

    using node_storage_base<Weight, Container>::node_storage_base;

    node_storage(const node_storage&) = default;

    node_storage& operator=(const node_storage&) noexcept = default;
  protected:
    ~node_storage() = default;

    node_storage(node_storage&&) noexcept = default;

    node_storage& operator=(node_storage&&) noexcept = default;

    template<alloc Allocator>
    constexpr node_storage(node_storage&& s, const Allocator& allocator) noexcept
      : base_type(std::move(s), allocator)
    {}
  };

  template<class Weight, class Container>
    requires std::is_empty_v<Weight>
  class node_storage<Weight, Container>
  {
  public:
    using weight_type = Weight;
    using size_type   = std::size_t;

    constexpr node_storage() noexcept = default;

    constexpr node_storage(const node_storage&) noexcept = default;

    constexpr node_storage& operator=(const node_storage&) noexcept = default;

    [[nodiscard]]
    constexpr friend bool operator==(const node_storage&, const node_storage&) noexcept = default;
  protected:
    constexpr node_storage(node_storage&&) noexcept = default;

    ~node_storage() = default;

    constexpr node_storage& operator=(node_storage&&) noexcept = default;

    constexpr void swap(node_storage&) noexcept {}
  };
}
