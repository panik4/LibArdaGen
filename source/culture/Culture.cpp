#include "culture/Culture.h"
#include "culture/CultureGroup.h"
#include <boost/archive/binary_iarchive.hpp>
#include <boost/archive/binary_oarchive.hpp>

namespace Arda {
template <class Archive>
void Culture::serialize(Archive &ar, const unsigned int /*version*/) {
  ar & name & adjective & centerOfCulture & colour & language & cultureGroup &
      visualType & cityStyle;
}
template void Culture::serialize(boost::archive::binary_oarchive &,
                                 unsigned int);
template void Culture::serialize(boost::archive::binary_iarchive &,
                                 unsigned int);
} // namespace Arda
